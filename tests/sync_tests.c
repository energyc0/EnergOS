#include <stdint.h>

#include "kernel/sync.h"
#include "kernel/syscall_defs.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "portable/syscall.h"
#include "test_port.h"
#include "test_support.h"

extern task_t *current_task;

static mutex_t test_mutex = MUTEX_INIT();
static semaphore_t test_semaphore = SEMAPHORE_INIT(1);
static volatile uint32_t shared_value;
static volatile uint32_t owner_holds_mutex;
static volatile uint32_t waiter_attempted_mutex;
static volatile uint32_t waiter_acquired_mutex;
static volatile uint32_t waiter_changed_data;
static volatile uint32_t waiter_attempted_semaphore;
static volatile uint32_t waiter_acquired_semaphore;

void Exit(void) { TEST_EXIT(2); }

void SVC_Handler_C(uint32_t *stack_frame) { (void)stack_frame; }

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

static void Waiter_Task(void *param) {
  (void)param;
  TEST_CHECK(owner_holds_mutex == 1);
  TEST_CHECK(Kernel_Mutex_Try_Lock(&test_mutex) == S_BUSY);
  TEST_CHECK(Kernel_Mutex_Unlock(&test_mutex) == S_NOT_OWNER);

  waiter_attempted_mutex = 1;
  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_SUCCESS);
  waiter_acquired_mutex = 1;
  TEST_CHECK(shared_value == 1);
  shared_value = 2;
  waiter_changed_data = 1;
  TEST_CHECK(Kernel_Mutex_Unlock(&test_mutex) == S_SUCCESS);

  waiter_attempted_semaphore = 1;
  TEST_CHECK(Kernel_Semaphore_Wait(&test_semaphore) == S_SUCCESS);
  waiter_acquired_semaphore = 1;
  TEST_CHECK(shared_value == 2);

  pPend_Task_Switch();
  TEST_EXIT(3);
}

static void Owner_Task(void *param) {
  (void)param;
  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_SUCCESS);
  TEST_CHECK(Kernel_Mutex_Lock(&test_mutex) == S_REENTER);
  TEST_CHECK(Kernel_Semaphore_Wait(&test_semaphore) == S_SUCCESS);

  TEST_CHECK(Kernel_Semaphore_Signal(&test_semaphore) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Signal(&test_semaphore) == S_SUCCESS);
  TEST_CHECK(Kernel_Semaphore_Wait(&test_semaphore) == S_SUCCESS);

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

  TEST_CHECK(Kernel_Semaphore_Signal(&test_semaphore) == S_SUCCESS);
  pPend_Task_Switch();

  TEST_CHECK(waiter_acquired_semaphore == 1);
  TEST_PASS("sync tests passed with real task switching");
}

static void Start_First_Task(test_svc_frame_t *frame) {
  TEST_CHECK(frame->r0 == SYSCALL_JUMP_FIRST_TASK);
  pSet_Current_Task_Privilege();
  pJump_First_Task();
}

int main(void) {
  TEST_CHECK(Kernel_Mutex_Lock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Mutex_Unlock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Mutex_Try_Lock(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Wait(0) == S_INVALID_ARGUMENT);
  TEST_CHECK(Kernel_Semaphore_Signal(0) == S_INVALID_ARGUMENT);

  uint32_t owner_tid = Task_Create("sync_owner", Owner_Task, 0, T_KERNEL);
  uint32_t waiter_tid = Task_Create("sync_waiter", Waiter_Task, 0, T_KERNEL);
  TEST_CHECK(owner_tid != 0 && waiter_tid != 0);

  current_task = Get_Task(owner_tid);
  TEST_CHECK(current_task != 0);
  current_task->state = T_RUNNING;

  Test_Port_Set_SVC_Handler(Start_First_Task);
  pSystem_Call(SYSCALL_JUMP_FIRST_TASK);
  TEST_CHECK(0);
  TEST_EXIT(4);
}
