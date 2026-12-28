#include "task.h"

#include <stddef.h>
#include <stdint.h>

#include "kassert.h"
#include "kernel/executable.h"
#include "kernel/fd.h"
#include "kernel/reaper.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "portable/uart.h"
#include "user/task_privilege.h"
#include "util/string.h"
#include "sync.h"
#include "util/slab.h"
#include "util/util.h"
#include "uart_queue.h"

#ifndef USE_MPU
// NULL-terminator for reading non null-termnated strings
#define STACK_CANARY 0xBEEBDE00
#endif

static task_t tasks[NTASKS];
static slab_t tasks_slab;
static int tasks_slab_initialized;

#ifdef USE_MPU
// Every stack is preceded by its own guard slot. The guard must not overlap a
// neighbouring stack, otherwise an overflow of one task would trip the MPU
// while the previous task is still using its own stack.
#define TASK_GUARD_WORDS (GUARD_REGION_SIZE / sizeof(uint32_t))
#define TASK_STACK_ALIGNMENT __attribute__((aligned(GUARD_REGION_SIZE)))
#else
#define TASK_GUARD_WORDS 0u
#define TASK_STACK_ALIGNMENT
#endif

// Guard slot followed by the usable stack.
#define TASK_STACK_SLOT_SIZE (TASK_GUARD_WORDS + TASK_STACK_SIZE)

static uint32_t kernel_tasks_stack[NTASKS]
                                  [TASK_STACK_SLOT_SIZE] TASK_STACK_ALIGNMENT;
static __attribute__((section(".user_bss"))) uint32_t
    user_tasks_stack[NTASKS][TASK_STACK_SLOT_SIZE] TASK_STACK_ALIGNMENT;

_Static_assert(offsetof(task_t, sp) == 0,
               "PendSV expects the saved stack pointer at offset zero");

// Mutex to access tasks_slab, task_count, and task_start_id.
mutex_t tasks_mutex = MUTEX_INIT();
static uint32_t task_count;
static tid_t task_start_id = 1;
task_t *current_task = 0;

static void Idle_Task(void *param) {
  (void)param;
  while (1);
}

static void Alarm_Task(void *param) {
  (void)param;
  while (1) {
    Kernel_Mutex_Lock(&tasks_mutex);
    for (uint32_t i = 0; i < NTASKS; i++) {
      task_t *task = &tasks[i];
      critical_state_t state = Enter_Critical();
      if (task->state == T_WAITING && task->wakeup_time <= pGet_Tick()) {
        task->state = T_READY;
      }
      Exit_Critical(state);
    }
    Kernel_Mutex_Unlock(&tasks_mutex);
    pPend_Task_Switch();
  }
}

void Kernel_Print_Tasks(void) {
  Kernel_Mutex_Lock(&tasks_mutex);
  for (int i = 0; i < NTASKS; i++) {
    task_t *task = &tasks[i];
    if (task->state == T_UNUSED) continue;
    Kernel_Mutex_Lock(&task->task_mutex);
    if (task->state != T_UNUSED) {
      pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"Task name: ");
      pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)task->name);
      pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)" ,TID: ");
      pUART_Send_Int(UART_CHANNEL_USER, task->tid);
      pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)" , state: ");
      switch (task->state) {
        case T_READY:
          pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"READY");
          break;
        case T_RUNNING:
          pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"RUNNING");
          break;
        case T_WAITING:
          pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"WAITING");
          break;
        case T_BLOCKED:
          pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"BLOCKED");
          break;
        case T_ZOMBIE:
          pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"ZOMBIE");
          break;
        default:
          Panic("Undefined task state");
      }
      pUART_Send_String(UART_CHANNEL_USER, (const uint8_t *)"\r\n");
    }
    Kernel_Mutex_Unlock(&task->task_mutex);
  }
  Kernel_Mutex_Unlock(&tasks_mutex);
}

static eos_err_code_t Init_Task_Slab(void) {
  if (tasks_slab_initialized) return EOS_ERR_OK;
  eos_err_code_t result =
      Slab_Init(&tasks_slab, tasks, sizeof(tasks), sizeof(tasks[0]));
  if (result != EOS_ERR_OK) return result;
  tasks_slab_initialized = 1;
  return EOS_ERR_OK;
}

#ifdef USE_MPU
static int Prepare_Task_Memory(task_t *task, const region_t *text,
                               const region_t *data, const region_t *stack,
                               enum task_privilege privilege) {
  mpu_config_t code, ram, guard;
  if (text && data) {
    int user = privilege == T_USER;
    if (pMpu_Set_Region(&code, text,
                        user ? MPU_ACC_FULL_RO_X : MPU_ACC_PRIV_RO_X) ||
        pMpu_Set_Region(&ram, data, user ? MPU_ACC_FULL_RW : MPU_ACC_PRIV_RW))
      return 0;
  } else {
    const task_t *parent = Get_Current_Task();
    if (text || data || !parent || parent->privilege != privilege) return 0;
    code = parent->text;
    ram = parent->data;
    text = &parent->regions.text;
    data = &parent->regions.data;
  }

  if (stack->base < GUARD_REGION_SIZE || !stack->size ||
      stack->size > UINTPTR_MAX - stack->base)
    return 0;
  region_t protected = {stack->base - GUARD_REGION_SIZE, GUARD_REGION_SIZE};
  if (pMpu_Set_Region(&guard, &protected, MPU_ACC_NONE)) return 0;
  task->text = code;
  task->data = ram;
  task->stack_guard = guard;
  task->regions =
      (mpu_regions_t){.text = *text, .data = *data, .stack = *stack};
  return 1;
}
#endif

static region_t Monolith_Stack(const task_t *task,
                               enum task_privilege privilege) {
  size_t idx = (size_t)(task - tasks);
  uintptr_t end = (uintptr_t)(privilege == T_KERNEL ? kernel_tasks_stack[idx]
                                                    : user_tasks_stack[idx]) +
                  sizeof(kernel_tasks_stack[0]);
  size_t bytes = TASK_STACK_SIZE * sizeof(uint32_t);
  return (region_t){end - bytes, bytes};
}

static void Init_Task_Context(task_t *task, const char *name,
                              task_entry_t entry,
                              enum task_privilege privilege) {
  strlcpy(task->name, name, sizeof(task->name));
  task->entry = entry;
  task->privilege = privilege;
  task->wait_node.value = 0;
  task->wait_node.next = 0;
  task->wait_mask = 0;
  task->wait_flags = EVENT_FLAG_NONE;
  task->wakeup_time = 0;
}

static void Init_Task(task_t *task, tid_t tid, const char *name,
                      task_entry_t entry, void *param,
                      enum task_privilege privilege) {
  Init_Task_Context(task, name, entry, privilege);
#ifndef USE_MPU
  region_t stack = Monolith_Stack(task, privilege);
  task->stack_top = stack.base + stack.size;
  task->sp =
      pTask_Stack_Init(task->stack_top, entry, param, privilege, STACK_CANARY);
#else
  task->sp = pTask_Stack_Init(Task_Stack_Top(task), entry, param, privilege,
                              &task->data);
#endif
  task->tid = tid;
  task->state = T_READY;
}

// Allocates a zeroed task slot. On success tasks_mutex stays locked.
static task_t *Alloc_Task(void) {
  Kernel_Mutex_Lock(&tasks_mutex);
  if (Init_Task_Slab() != EOS_ERR_OK) {
    Kernel_Mutex_Unlock(&tasks_mutex);
    return 0;
  }

  task_t *task = Slab_Alloc(&tasks_slab);
  if (task == 0) {
    Kernel_Mutex_Unlock(&tasks_mutex);
    return 0;
  }

  *task = (task_t){0};
  return task;
}

static tid_t Finish_Task_Create(task_t *task) {
  task_count++;
  tid_t ret = task->tid;
  Kernel_Mutex_Unlock(&tasks_mutex);
  return ret;
}

#ifdef USE_MPU
tid_t Task_Create_With_Region(const char *name, task_entry_t entry, void *param,
                              enum task_privilege privilege,
                              const region_t *text, const region_t *data,
                              const region_t *stack) {
  if (!name || !entry || (privilege != T_USER && privilege != T_KERNEL))
    return 0;

  task_t *task = Alloc_Task();
  if (!task) return 0;
  region_t local;
  if (!stack) {
    local = Monolith_Stack(task, privilege);
    stack = &local;
  }
  if (!Prepare_Task_Memory(task, text, data, stack, privilege)) {
    Slab_Free(&tasks_slab, task);
    Kernel_Mutex_Unlock(&tasks_mutex);
    return 0;
  }
  Init_Task(task, task_start_id++, name, entry, param, privilege);
  return Finish_Task_Create(task);
}

#endif

tid_t Task_Create(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege) {
#ifdef USE_MPU
  const task_t *parent = Get_Current_Task();
  if (parent && parent->privilege == privilege)
    return Task_Create_With_Region(name, entry, param, privilege, NULL, NULL,
                                   NULL);
  mpu_regions_t regions = pMpu_Builtin_Regions(privilege);
  return Task_Create_With_Region(name, entry, param, privilege, &regions.text,
                                 &regions.data, NULL);
#else
  if (name == 0 || entry == 0 || (privilege != T_USER && privilege != T_KERNEL))
    return 0;

  task_t *task = Alloc_Task();
  if (task == 0) return 0;

  Init_Task(task, task_start_id++, name, entry, param, privilege);
  return Finish_Task_Create(task);
#endif
}

void Task_Replace(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege) {
  if (!name || !entry) return;
  if (privilege != T_USER && privilege != T_KERNEL) return;

  task_t *task = Get_Current_Task();
  if (!task || task->state != T_RUNNING) return;
  if (task->privilege == T_USER && privilege == T_KERNEL) return;

#ifdef USE_MPU
  mpu_regions_t regions;
  if (pMpu_Is_Slot_Address((uintptr_t)entry)) {
    enx_slot_metadata_t metadata;
    if (!Is_Entry_Address((uintptr_t)entry, &metadata)) return;
    enum task_privilege required =
        (metadata.flags & ENX_SLOT_FL_KERNEL) ? T_KERNEL : T_USER;
    if (privilege != required) return;
    regions = metadata.regions;
  } else {
    regions = pMpu_Builtin_Regions(privilege);
    regions.stack = Monolith_Stack(task, privilege);
  }
#endif

  critical_state_t state = Enter_Critical();
#ifdef USE_MPU
  if (!Prepare_Task_Memory(task, &regions.text, &regions.data, &regions.stack,
                           privilege)) {
    Exit_Critical(state);
    return;
  }
#else
  region_t stack = Monolith_Stack(task, privilege);
  task->stack_top = stack.base + stack.size;
#endif
  Init_Task_Context(task, name, entry, privilege);
  pSet_Current_Task_Context();
  Exit_Critical(state);
  pTask_Stack_Replace(Task_Stack_Top(task), task->entry, param, privilege);
}

void Kernel_Task_Sleep(uint32_t ticks) {
  if (ticks == 0) return;
  Kernel_Mutex_Lock(&tasks_mutex);
  task_t *task = Get_Current_Task();
  critical_state_t state = Enter_Critical();
  task->state = T_WAITING;
  task->wakeup_time = pGet_Tick() + ticks;
  Exit_Critical(state);
  Kernel_Mutex_Unlock(&tasks_mutex);
  pPend_Task_Switch();
}

eos_err_code_t Task_Wait(tid_t tid) {
  task_t *caller = Get_Current_Task();
  if (!caller || caller->state != T_RUNNING || !tid || tid == caller->tid)
    return EOS_ERR_INVALID_ARGUMENT;

  critical_state_t state = Enter_Critical();
  task_t *target = Get_Task(tid);
  if (!target || target->state == T_UNUSED) {
    Exit_Critical(state);
    return target ? EOS_ERR_OK : EOS_ERR_NO_ENTRY;
  }

  task_t *link = target;
  while (link && link->state == T_BLOCKED && !link->wait_node.value) {
    link = link->wait_target;
    if (link == caller) {
      Exit_Critical(state);
      return EOS_ERR_BUSY;
    }
  }

  caller->wait_target = target;
  caller->wait_node.value = NULL;
  caller->wait_node.next = target->waiters_list_root;
  target->waiters_list_root = &caller->wait_node;
  caller->state = T_BLOCKED;
  Exit_Critical(state);

  pPend_Task_Switch();
  return EOS_ERR_OK;
}

static void Task_Detach_Waiter(task_t *task) {
  if (task->state != T_BLOCKED || task->wait_node.value) return;

  task_t *target = task->wait_target;
  if (!target) return;

  list_t *previous = NULL;
  list_t *node = target->waiters_list_root;
  while (node && node != &task->wait_node) {
    previous = node;
    node = node->next;
  }

  if (node) {
    if (previous)
      previous->next = node->next;
    else
      target->waiters_list_root = node->next;
  }
  task->wait_node.next = NULL;
  task->wait_target = NULL;
}

tid_t Task_Fault_Delete(task_t *task) {
  if (!task) return 0;

  critical_state_t state = Enter_Critical();
  if (task->state == T_UNUSED || task->state == T_ZOMBIE) {
    Exit_Critical(state);
    return 0;
  }

  tid_t tid = task->tid;
  // The fault handler cannot release the task immediately: it is still running
  // on the stack it would free. Only mark it and let the reaper finish.
  Task_Detach_Waiter(task);
  task->state = T_ZOMBIE;
  Reaper_Task_Enqueue(task);
  Exit_Critical(state);
  return tid;
}

static void Task_Wake_Waiters(task_t *task) {
  list_t *node = task->waiters_list_root;
  task->waiters_list_root = NULL;
  while (node) {
    task_t *waiter = CONTAINER_OF(node, task_t, wait_node);
    node = node->next;
    waiter->wait_node.next = NULL;
    waiter->wait_target = NULL;
    if (waiter->state == T_BLOCKED) waiter->state = T_READY;
  }
}

void Task_Free(task_t *task) {
  if (!task) return;

  critical_state_t state = Enter_Critical();
  if (task->state == T_UNUSED) {
    Exit_Critical(state);
    return;
  }

  Task_Detach_Waiter(task);
  task->state = T_UNUSED;
  Task_Wake_Waiters(task);
  task_count--;
  if (task != current_task) Slab_Free(&tasks_slab, task);
  Exit_Critical(state);
}

void Task_Release_Scheduler_Locks(task_t *task) {
  if (!task) return;

  // Try_Lock transfers a dead owner's mutex to us (S_DEADTASK) and succeeds if
  // the mutex is free. A mutex owned by a live task is left untouched.
  sync_result_t result = Kernel_Mutex_Try_Lock(&tasks_mutex);
  if (result == S_SUCCESS || result == S_DEADTASK)
    Kernel_Mutex_Unlock(&tasks_mutex);

  result = Kernel_Mutex_Try_Lock(&task->task_mutex);
  if (result == S_SUCCESS || result == S_DEADTASK)
    Kernel_Mutex_Unlock(&task->task_mutex);
}

void Scheduler_Switch(void) {
  task_t *previous_task = current_task;
  uint32_t start = current_task ? ((current_task - tasks + 1) % NTASKS) : 0;
  critical_state_t state = Enter_Critical();
  for (uint32_t i = 0; i < NTASKS; i++) {
    uint32_t idx = (start + i) % NTASKS;
    if (tasks[idx].state == T_UNUSED || tasks[idx].state == T_ZOMBIE) continue;

    if (tasks[idx].state == T_READY) {
      task_t *next_task = &tasks[idx];
      if (current_task && current_task->state == T_RUNNING)
        current_task->state = T_READY;
      next_task->state = T_RUNNING;

      current_task = next_task;
      if (previous_task && previous_task != next_task &&
          previous_task->state == T_UNUSED) {
        Slab_Free(&tasks_slab, previous_task);
      }
      break;
    }
  }
  Exit_Critical(state);
}

void Scheduler_Start(void) {
  Task_Create("Idle_Task", Idle_Task, 0, T_KERNEL);
  Task_Create("Alarm_Task", Alarm_Task, 0, T_KERNEL);
  pDisable_IRQ();
  pScheduler_Init();
  current_task = &tasks[0];
  current_task->state = T_RUNNING;
  pEnable_IRQ();
  // Pick the first task
  pStart_First_Task();
}

task_t *Get_Task(tid_t tid) {
  for (uint32_t i = 0; i < NTASKS; i++) {
    if (tasks[i].tid == tid) return &tasks[i];
  }
  return 0;
}

task_t *Get_Current_Task(void) { return current_task; }

tid_t Get_Current_Tid(void) {
  task_t *task = Get_Current_Task();
  return task ? task->tid : 0;
}

int Is_Owner_Gone(tid_t tid) {
  task_t *owner = Get_Task(tid);
  return owner == 0 || owner->state == T_ZOMBIE || owner->state == T_UNUSED;
}

void Kernel_Exit() {
  tid_t tid = Get_Current_Tid();
  if (tid != 0) Fd_Release_Task(tid);
  Task_Free(Get_Current_Task());
  pPend_Task_Switch();
}
