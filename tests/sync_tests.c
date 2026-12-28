#include <stdint.h>

#include "kernel/executable.h"
#include "kernel/sync.h"
#include "kernel/syscall_defs.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "portable/syscall.h"
#include "test_port.h"
#include "test_support.h"
#include "stm32f411xe.h"

// Only this entry and its stack are accessible in unprivileged slot code.
__attribute__((section(".test_slot"), naked)) static void Slot_Entry(
    void *param __attribute__((unused))) {
  __asm volatile("svc 0\n"
                 "b .");
}

int Is_Entry_Address(uintptr_t addr, enx_slot_metadata_t *metadata) {
  if (addr != (uintptr_t)Slot_Entry) return 0;
  *metadata = (enx_slot_metadata_t){
      .entry_address = Slot_Entry,
      .flags = ENX_SLOT_FL_BUSY,
      .regions = {.text = {0x08008000u, 0x4000},
                  .data = {0x2001c000u, 0x2000},
                  .stack = {0x2001c100u, 0x1f00}}};
  return 1;
}

extern task_t *current_task;
extern void Event_Remove_Task(task_t *task);
extern void pSet_Current_Task_Context(void);
extern void Test_SVC_Handler_C(test_svc_frame_t *frame);

static mutex_t test_mutex = MUTEX_INIT();
static mutex_t dead_owner_mutex = MUTEX_INIT();
static spinlock_t test_spinlock = SPINLOCK_INIT();
static semaphore_binary_t test_semaphore = SEMAPHORE_BINARY_INIT();
static semaphore_counter_t test_counter = SEMAPHORE_COUNTER_INIT(2);
static event_t test_event = {0};
static event_t test_wait_all_event = {0};
static volatile uint32_t shared_value;
static volatile uint32_t owner_holds_mutex;
static volatile uint32_t waiter_attempted_mutex;
static volatile uint32_t waiter_acquired_mutex;
static volatile uint32_t waiter_changed_data;
static volatile uint32_t waiter_attempted_semaphore;
static volatile uint32_t waiter_acquired_semaphore;
static volatile uint32_t event_first_woken;
static volatile uint32_t event_second_woken;
static volatile uint32_t wait_all_event_woken;
// Not a real task: it only impersonates the caller. TIDs are never reused, so
// a non-zero value is enough to make it distinguishable from "no owner".
static task_t simulated_mutex_waiter = {.tid = 1000};

void Exit(void) { pSystem_Call(SYSCALL_EXIT); }

static task_t *original_task;
static tid_t original_tid;
static volatile tid_t exited_tid;

void Fd_Release_Task(tid_t tid) { exited_tid = tid; }

void SVC_Handler_C(uint32_t *stack_frame) {
  Test_SVC_Handler_C((test_svc_frame_t *)stack_frame);
}

uint32_t pIRQ_Save(void) {
  uint32_t state;
  __asm volatile("mrs %0, primask\n\tcpsid i" : "=r"(state) : : "memory");
  return state;
}

void pIRQ_Restore(uint32_t state) {
  __asm volatile("msr primask, %0" : : "r"(state) : "memory");
}

void pPend_Task_Switch(void) {
  *(volatile uint32_t *)0xE000ED04 |= 1u << 28;
  __asm volatile("dsb\n\tisb" : : : "memory");
}

uint32_t pSystem_Call(uint32_t sysnum) {
  register uint32_t r0 __asm__("r0") = sysnum;
  __asm volatile("svc 0" : "+r"(r0) : : "memory");
  return r0;
}

static tid_t user_tid;
static volatile unsigned user_replacements;

static void User_Entry(void *param) {
  (void)param;
  pSystem_Call(SYSCALL_EXECUTE);
  pSystem_Call(0);
}

static void User_Replacement(void *param) {
  uint32_t control;
  __asm volatile("mrs %0, control" : "=r"(control));
  if ((control & 3u) != 3u || param != &user_tid) pSystem_Call(0);
  if (++user_replacements < 128) {
    pSystem_Call(SYSCALL_EXECUTE);
    pSystem_Call(0);
  }
}

static task_t *kernel_caller;
static uintptr_t old_top;
static uintptr_t old_guard;

// Inspect the registers before a C prologue can modify them.
__attribute__((naked)) static void Check_User_Registers(
    void *param __attribute__((unused))) {
  __asm volatile(
      "orr r1, r4, r5\n"
      "orr r1, r1, r6\n"
      "orr r1, r1, r7\n"
      "orr r1, r1, r8\n"
      "orr r1, r1, r9\n"
      "orr r1, r1, r10\n"
      "orrs r1, r1, r11\n"
      "beq User_Entry\n"
      "movs r0, #0\n"
      "svc 0\n"
      "b .");
}

static void Return_From_Slot(test_svc_frame_t *frame) {
  task_t *task = current_task;
  TEST_CHECK(task->entry == Slot_Entry && task->tid == user_tid);
  TEST_CHECK(task->privilege == T_USER && Task_Stack_Top(task) == 0x2001e000u);
  TEST_CHECK((uintptr_t)frame == Task_Stack_Top(task) - sizeof(*frame));
  TEST_CHECK(frame->r0 == 42 && frame->pc == 0x08008002u);
  TEST_CHECK(task->regions.text.base == 0x08008000u &&
             task->regions.text.size == 0x4000u);
  TEST_CHECK(task->regions.data.base == 0x2001c000u &&
             task->regions.data.size == 0x2000u);
  TEST_CHECK(task->regions.stack.base == 0x2001c100u &&
             task->regions.stack.size == 0x1f00u);
  TEST_CHECK(task->stack_guard.base == 0x2001c000u);
  TEST_CHECK(task->text.rasr == 0x0600001bu);
  TEST_CHECK(task->data.rasr == 0x13000019u);
  MPU->CTRL = 0;
  __DSB();
  __ISB();
  TEST_PASS("sync and kernel, user and slot replacement passed");
}

static void Replace_From_SVC(test_svc_frame_t *frame) {
  task_t *task = current_task;
  TEST_CHECK(task == kernel_caller && task->tid == user_tid);
  TEST_CHECK(task->privilege == T_USER && task->state == T_RUNNING);
  TEST_CHECK(Task_Stack_Top(task) != old_top &&
             task->stack_guard.base != old_guard);
  TEST_CHECK(task->text.rasr == 0x06000021u);
  TEST_CHECK(task->data.rasr == 0x1300e01fu);
  TEST_CHECK(task->stack_guard.rasr == 0x1000000fu);
  if (user_replacements) TEST_CHECK(task->entry == User_Replacement);
  if (frame->r0 == SYSCALL_EXIT) {
    TEST_CHECK(user_replacements == 128);
    TEST_CHECK((uintptr_t)Slot_Entry == 0x08008001u);
    Task_Replace("unknown", (task_entry_t)0x08008005u, 0, T_USER);
    TEST_CHECK(task->entry == User_Replacement);
    Test_Port_Set_SVC_Handler(Return_From_Slot);
    MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
    __DSB();
    __ISB();
    Task_Replace("slot", Slot_Entry, (void *)42, T_USER);
    TEST_CHECK(0);
  }
  TEST_CHECK(frame->r0 == SYSCALL_EXECUTE);
  Task_Replace("user", User_Replacement, &user_tid, T_USER);
  TEST_CHECK(0);
}

static void Drop_Privilege_From_SVC(test_svc_frame_t *frame) {
  TEST_CHECK(frame->r0 == SYSCALL_EXECUTE);
  task_t *task = current_task;
  TEST_CHECK(task->tid == user_tid && task->privilege == T_KERNEL);
  kernel_caller = task;
  old_top = Task_Stack_Top(task);
  old_guard = task->stack_guard.base;
  TEST_CHECK(task->text.rasr == 0x0500001fu);
  TEST_CHECK(task->data.rasr == 0x1100001fu);
  Test_Port_Set_SVC_Handler(Replace_From_SVC);
  Task_Replace("user", Check_User_Registers, 0, T_USER);
  TEST_CHECK(0);
}

static void Waiter_Task(void *param) {
  TEST_CHECK(owner_holds_mutex == 1);
  TEST_CHECK(Kernel_Mutex_Try_Lock(&test_mutex) == S_BUSY);
  uint32_t irq_state = pIRQ_Save();
  pIRQ_Restore(irq_state);
  TEST_CHECK(irq_state == 0);
  TEST_CHECK(Kernel_Mutex_Unlock(&test_mutex) == S_NOT_OWNER);

  waiter_attempted_mutex = 1;
  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_SUCCESS);
  waiter_acquired_mutex = 1;
  TEST_CHECK(shared_value == 1);
  shared_value = 2;
  waiter_changed_data = 1;
  TEST_CHECK(Kernel_Mutex_Unlock(&test_mutex) == S_SUCCESS);

  waiter_attempted_semaphore = 1;
  TEST_CHECK(Kernel_Semaphore_Binary_Take(&test_semaphore) == S_SUCCESS);
  waiter_acquired_semaphore = 1;
  TEST_CHECK(shared_value == 2);

  TEST_CHECK(Task_Wait((tid_t)param) == EOS_ERR_OK);
  TEST_CHECK(exited_tid == original_tid && original_task->state == T_UNUSED);
  Test_Port_Set_SVC_Handler(Drop_Privilege_From_SVC);
  user_tid = Task_Create("kernel", User_Entry, 0, T_KERNEL);
  TEST_CHECK(user_tid != 0);
  while (1) pPend_Task_Switch();
}

static void Event_Waiter_Task(void *param) {
  uint32_t wake_bit = (uint32_t)(uintptr_t)param;
  for (uint32_t generation = 0; generation < 2; generation++) {
    TEST_CHECK(Kernel_Event_Wait(&test_event, 1, EVENT_FLAG_CLEAR_WAKE) ==
               S_SUCCESS);
    task_t *task = Get_Current_Task();
    TEST_CHECK(!task->wait_node.value && !task->wait_node.next);
    if (generation == 0) {
      event_first_woken |= wake_bit;
    } else {
      event_second_woken |= wake_bit;
    }
  }
  while (1) pPend_Task_Switch();
}

static void Wait_All_Event_Task(void *param) {
  (void)param;
  TEST_CHECK(Kernel_Event_Wait(&test_wait_all_event, 3,
                               EVENT_FLAG_WAIT_ALL | EVENT_FLAG_CLEAR_WAKE) ==
             S_SUCCESS);
  wait_all_event_woken = 1;
  while (1) pPend_Task_Switch();
}

static void Reuse_Entry(void *param) {
  (void)param;
  while (1) pPend_Task_Switch();
}

// A task slot can be reused by Task_Create() after Task_Free(). The owner is
// stored as a TID, so the dead owner is still recognised: Get_Task() returns
// either the zombie/UNUSED slot or nothing at all for an old TID.
static void Test_Mutex_Owner_Slot_Reuse(void) {
  static mutex_t mutex = MUTEX_INIT();
  task_t *caller = Get_Current_Task();

  tid_t dead_tid = Task_Create("slot_dead", Reuse_Entry, 0, T_KERNEL);
  TEST_CHECK(dead_tid != 0);
  task_t *dead_task = Get_Task(dead_tid);
  TEST_CHECK(dead_task != 0);

  current_task = dead_task;
  dead_task->state = T_RUNNING;
  TEST_CHECK(Kernel_Mutex_Lock(&mutex) == S_SUCCESS);

  // Free the slot in the name of the caller so the slab gets it back, then
  // allocate a new task that lands on the very same slot.
  current_task = caller;
  Task_Free(dead_task);

  tid_t live_tid = Task_Create("slot_live", Reuse_Entry, 0, T_KERNEL);
  TEST_CHECK(live_tid != 0 && live_tid != dead_tid);
  task_t *live_task = Get_Task(live_tid);
  TEST_CHECK(live_task == dead_task);
  TEST_CHECK(Get_Task(dead_tid) == 0);

  current_task = live_task;
  live_task->state = T_RUNNING;
  // With a pointer-based owner this would see the reused slot in T_READY and
  // block forever. The TID check must still report the dead owner.
  TEST_CHECK(Kernel_Mutex_Lock(&mutex) == S_DEADTASK);
  TEST_CHECK(Kernel_Mutex_Unlock(&mutex) == S_SUCCESS);

  current_task = caller;
  live_task->state = T_READY;
  Task_Free(live_task);
}

static void Test_Mutex_Dead_Owner(void) {
  task_t *owner = Get_Current_Task();
  TEST_CHECK(Kernel_Mutex_Lock(&dead_owner_mutex) == S_SUCCESS);

  owner->state = T_UNUSED;
  simulated_mutex_waiter.state = T_RUNNING;
  current_task = &simulated_mutex_waiter;
  // A dead owner hands the mutex to the caller and reports S_DEADTASK so the
  // caller can recover the abandoned resource, then owns it.
  TEST_CHECK(Kernel_Mutex_Lock(&dead_owner_mutex) == S_DEADTASK);
  TEST_CHECK(Kernel_Mutex_Try_Lock(&dead_owner_mutex) == S_REENTER);
  TEST_CHECK(Kernel_Mutex_Unlock(&dead_owner_mutex) == S_SUCCESS);

  current_task = owner;
  owner->state = T_RUNNING;
}

static void Event_Waiter_One(void *param) {
  (void)param;
  Event_Waiter_Task((void *)(uintptr_t)1);
}

static void Event_Waiter_Two(void *param) {
  (void)param;
  Event_Waiter_Task((void *)(uintptr_t)2);
}

static void Test_Event_Immediate_Cases(void) {
  static event_t event = {0};

  TEST_CHECK(Kernel_Event_Wait(0, 1, EVENT_FLAG_NONE) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Event_Wait(&event, 0, EVENT_FLAG_NONE) ==
             S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Event_Signal(0, 1, EVENT_SIGNAL_FLAG_WAKE_ONE) ==
             S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Event_Signal(&event, 0, EVENT_SIGNAL_FLAG_WAKE_ONE) ==
             S_INVALID_ARGUMENT);

  TEST_CHECK(Kernel_Event_Signal(&event, 3, (event_signal_flag_bits_t)0) ==
             S_SUCCESS);
  TEST_CHECK(Kernel_Event_Wait(&event, 3, EVENT_FLAG_WAIT_ALL) == S_SUCCESS);
  TEST_CHECK(Kernel_Event_Clear_Bits(&event, 0) == 3);
  TEST_CHECK(Kernel_Event_Wait(&event, 1, EVENT_FLAG_CLEAR_WAKE) == S_SUCCESS);
  TEST_CHECK(Kernel_Event_Clear_Bits(&event, 0) == 2);

  TEST_CHECK(Kernel_Event_Signal(&event, 1, (event_signal_flag_bits_t)0) ==
             S_SUCCESS);
  TEST_CHECK(Kernel_Event_Wait(&event, 3, EVENT_FLAG_NONE) == S_SUCCESS);
  TEST_CHECK(Kernel_Event_Clear_Bits(&event, 0) == 3);
  TEST_CHECK(Kernel_Event_Wait(&event, 3,
                               EVENT_FLAG_WAIT_ALL | EVENT_FLAG_CLEAR_WAKE) ==
             S_SUCCESS);
  TEST_CHECK(Kernel_Event_Clear_Bits(&event, 0) == 0);
}

extern uint32_t __stack_top;
static unsigned replacements;
static uintptr_t original_top;
static uintptr_t replacement_psp;

static uintptr_t Read_MSP(void) {
  uintptr_t sp;
  __asm volatile("mrs %0, msp" : "=r"(sp));
  return sp;
}

static void Replacement_Task(void *param) {
  task_t *task = Get_Current_Task();
  uintptr_t psp;
  __asm volatile("mrs %0, psp" : "=r"(psp));
  if (!replacements) replacement_psp = psp;
  TEST_CHECK(psp == replacement_psp && Task_Stack_Top(task) == original_top);
  TEST_CHECK(Read_MSP() == (uintptr_t)&__stack_top);
  TEST_CHECK(param == &original_tid);
  TEST_CHECK(task == original_task && task->tid == original_tid);
  TEST_CHECK(Get_Task(original_tid) == task);
  TEST_CHECK(task->state == T_RUNNING && task->privilege == T_KERNEL);
  TEST_CHECK(task->entry == Replacement_Task);
  TEST_CHECK(task->waiters_list_root);
  TEST_CHECK(task->name[0] == 'n' && task->name[3] == 0);
  TEST_CHECK(task->wakeup_time == 0 && !task->wait_node.value);
  TEST_CHECK(!task->wait_node.next);
  if (++replacements < 128) {
    pSystem_Call(SYSCALL_EXECUTE);
    TEST_CHECK(0);
  }
  TEST_CHECK(!Task_Create("full", Reuse_Entry, 0, T_KERNEL));
  pPend_Task_Switch();
  TEST_CHECK(Get_Current_Task() == original_task);
  TEST_CHECK(Get_Current_Tid() == original_tid);
  // Returning must branch to Kernel_Exit via LR.
}

static void Replace_Kernel_From_SVC(test_svc_frame_t *frame) {
  TEST_CHECK(frame->r0 == SYSCALL_EXECUTE);
  TEST_CHECK(current_task == original_task &&
             current_task->privilege == T_KERNEL);
  Task_Replace("new", Replacement_Task, &original_tid, T_KERNEL);
}

static void Test_Event_Removal(void) {
  event_t event = {0};
  task_t waiters[3] = {0};
  // Keep PendSV pending until the real current task has been restored.
  critical_state_t state = Enter_Critical();
  task_t *owner = current_task;
  for (unsigned i = 0; i < 3; ++i) {
    current_task = &waiters[i];
    current_task->state = T_RUNNING;
    TEST_CHECK(Kernel_Event_Wait(&event, 1, EVENT_FLAG_NONE) == S_SUCCESS);
    TEST_CHECK(current_task->state == T_BLOCKED);
    TEST_CHECK(current_task->wait_node.value == &event);
  }
  current_task = owner;
  Event_Remove_Task(&waiters[1]);
  TEST_CHECK(!waiters[1].wait_node.value && !waiters[1].wait_node.next);
  TEST_CHECK(waiters[0].wait_node.next == &waiters[2].wait_node);
  TEST_CHECK(Kernel_Event_Signal(&event, 1, EVENT_SIGNAL_FLAG_NONE) ==
             S_SUCCESS);
  TEST_CHECK(waiters[0].state == T_READY && waiters[2].state == T_READY);
  TEST_CHECK(waiters[1].state == T_BLOCKED);
  Exit_Critical(state);
}

static void Owner_Task(void *param) {
  (void)param;
  Test_Mutex_Owner_Slot_Reuse();
  Test_Mutex_Dead_Owner();

  TEST_CHECK(Spinlock_Unlock(&test_spinlock) == S_NOT_OWNER);
  TEST_CHECK(Spinlock_Lock(&test_spinlock) == S_SUCCESS);
  TEST_CHECK(Spinlock_Lock(&test_spinlock) == S_REENTER);
  TEST_CHECK(Spinlock_Unlock(&test_spinlock) == S_SUCCESS);

  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_SUCCESS);
  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_REENTER);
  TEST_CHECK(Kernel_Semaphore_Binary_Take(&test_semaphore) == S_SUCCESS);

  TEST_CHECK(Kernel_Semaphore_Binary_Give(&test_semaphore) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Binary_Give(&test_semaphore) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Binary_Take(&test_semaphore) == S_SUCCESS);

  TEST_CHECK(Kernel_Semaphore_Counter_Take(&test_counter) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Counter_Take(&test_counter) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Counter_Give(&test_counter) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Counter_Give(&test_counter) == S_SUCCESS);

  shared_value = 1;
  owner_holds_mutex = 1;
  pPend_Task_Switch();

  TEST_CHECK(waiter_attempted_mutex == 1);
  TEST_CHECK(waiter_acquired_mutex == 0);
  TEST_CHECK(waiter_changed_data == 0);
  TEST_CHECK(shared_value == 1);
  TEST_CHECK(Kernel_Mutex_Unlock(&test_mutex) == S_SUCCESS);
  pPend_Task_Switch();

  TEST_CHECK(waiter_acquired_mutex == 1);
  TEST_CHECK(waiter_changed_data == 1);
  TEST_CHECK(shared_value == 2);
  TEST_CHECK(waiter_attempted_semaphore == 1);
  TEST_CHECK(waiter_acquired_semaphore == 0);

  TEST_CHECK(Kernel_Semaphore_Binary_Give(&test_semaphore) == S_SUCCESS);
  pPend_Task_Switch();

  TEST_CHECK(waiter_acquired_semaphore == 1);
  TEST_CHECK(Kernel_Event_Signal(&test_event, 1, EVENT_SIGNAL_FLAG_WAKE_ONE) ==
             S_SUCCESS);
  pPend_Task_Switch();
  TEST_CHECK(event_first_woken == 1 || event_first_woken == 2);

  TEST_CHECK(Kernel_Event_Signal(&test_event, 1, EVENT_SIGNAL_FLAG_WAKE_ONE) ==
             S_SUCCESS);
  pPend_Task_Switch();
  TEST_CHECK(event_first_woken == 3);

  TEST_CHECK(Kernel_Event_Signal(&test_event, 1, (event_signal_flag_bits_t)0) ==
             S_SUCCESS);
  pPend_Task_Switch();
  TEST_CHECK(event_second_woken == 3);

  TEST_CHECK(Kernel_Event_Signal(&test_wait_all_event, 1,
                                 (event_signal_flag_bits_t)0) == S_SUCCESS);
  pPend_Task_Switch();
  TEST_CHECK(wait_all_event_woken == 0);
  TEST_CHECK(Kernel_Event_Signal(&test_wait_all_event, 2,
                                 (event_signal_flag_bits_t)0) == S_SUCCESS);
  pPend_Task_Switch();
  TEST_CHECK(wait_all_event_woken == 1);
  Test_Event_Removal();
  original_task = Get_Current_Task();
  original_tid = Get_Current_Tid();
  original_top = Task_Stack_Top(original_task);
  while (Task_Create("fill", Reuse_Entry, 0, T_KERNEL)) {
  }
  Test_Port_Set_SVC_Handler(Replace_Kernel_From_SVC);
  original_task->wakeup_time = 42;
  pSystem_Call(SYSCALL_EXECUTE);
  TEST_CHECK(0);
}

static void Start_First_Task(test_svc_frame_t *frame) {
  TEST_CHECK(frame->r0 == SYSCALL_JUMP_TASK);
  pSet_Current_Task_Context();
  pJump_Task();
}

int main(void) {
  TEST_CHECK((uintptr_t)pGet_Text_Entry(0x08020000u) == 0x08020001u);
  TEST_CHECK((uintptr_t)pGet_Text_Entry(0x08020001u) == 0x08020001u);
  TEST_CHECK(!pTask_Entry_Is_Valid(0));
  TEST_CHECK(!pTask_Entry_Is_Valid((task_entry_t)0x08020000u));
  TEST_CHECK(pTask_Entry_Is_Valid((task_entry_t)0x08020001u));

  TEST_CHECK(Kernel_Mutex_Lock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Mutex_Unlock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Mutex_Try_Lock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Counter_Take(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Counter_Give(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Binary_Take(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Binary_Give(0) == S_INVALID_ARGUMENT);
  Test_Event_Immediate_Cases();

  tid_t owner_tid = Task_Create("sync_owner", Owner_Task, 0, T_KERNEL);
  tid_t waiter_tid =
      Task_Create("sync_waiter", Waiter_Task, (void *)owner_tid, T_KERNEL);
  tid_t event_waiter_one_tid =
      Task_Create("event_waiter_one", Event_Waiter_One, 0, T_KERNEL);
  tid_t event_waiter_two_tid =
      Task_Create("event_waiter_two", Event_Waiter_Two, 0, T_KERNEL);
  tid_t wait_all_event_tid =
      Task_Create("wait_all_event", Wait_All_Event_Task, 0, T_KERNEL);
  TEST_CHECK(owner_tid != 0 && waiter_tid != 0 && event_waiter_one_tid != 0 &&
             event_waiter_two_tid != 0 && wait_all_event_tid != 0);

  current_task = Get_Task(owner_tid);
  TEST_CHECK(current_task != 0);
  current_task->state = T_RUNNING;

  Test_Port_Set_SVC_Handler(Start_First_Task);
  pSystem_Call(SYSCALL_JUMP_TASK);
  TEST_CHECK(0);
  TEST_EXIT(4);
}
