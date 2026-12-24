#include "task.h"

#include <stddef.h>
#include <stdint.h>

#include "kassert.h"
#include "kernel/fd.h"
#include "kernel/reaper.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "portable/uart.h"
#include "util/string.h"
#include "sync.h"
#include "util/slab.h"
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

#ifndef USE_MPU
static void Init_Task(task_t *task, tid_t tid, const char *name,
                      void (*entry)(void *param), void *param,
                      enum task_privilege privilege) {
#else
static void Init_Task(task_t *task, tid_t tid, const char *name,
                      void (*entry)(void *param), void *param,
                      enum task_privilege privilege, uint32_t *text_region_base,
                      size_t text_region_size_field, uint32_t *data_region_base,
                      size_t data_region_size_field) {
#endif
  size_t task_idx = (size_t)(task - tasks);
  uint32_t *stack_slot = (privilege == T_KERNEL) ? kernel_tasks_stack[task_idx]
                                                 : user_tasks_stack[task_idx];
  // The usable stack follows its dedicated guard slot, so an overflow reaches
  // the guard immediately (the stack grows downwards).
  uint32_t *task_stack = stack_slot + TASK_GUARD_WORDS;

  task->entry = entry;
#ifndef USE_MPU
  task->sp = pTask_Stack_Init(task_stack + TASK_STACK_SIZE - 1, entry, param,
                              privilege, STACK_CANARY);
#else
  task->sp = pTask_Stack_Init(task_stack + TASK_STACK_SIZE - 1, entry, param,
                              privilege);

  task->text_region_base = text_region_base;
  task->text_region_size_field = text_region_size_field;
  task->data_region_base = data_region_base;
  task->data_region_size_field = data_region_size_field;
  task->guard_base = stack_slot;
#endif

  strlcpy(task->name, name, sizeof(task->name));
  task->tid = tid;
  task->state = T_READY;
  task->privilege = privilege;
  task->wait_node.value = 0;
  task->wait_node.next = 0;
  task->wait_event = 0;
  task->wait_mask = 0;
  task->wait_flags = EVENT_FLAG_NONE;
  task->wakeup_time = 0;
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
tid_t Task_Create_With_Region(const char *name, void (*entry)(void *param),
                              void *param, enum task_privilege privilege,
                              uint32_t *text_region_base,
                              size_t text_region_size_field,
                              uint32_t *data_region_base,
                              size_t data_region_size_field) {
  if (name == 0 || entry == 0 || (privilege != T_USER && privilege != T_KERNEL))
    return 0;

  // Each region is either absent (both fields zero) or fully described.
  if ((text_region_base == 0) != (text_region_size_field == 0)) return 0;
  if ((data_region_base == 0) != (data_region_size_field == 0)) return 0;

  // A dedicated region for data and a dedicated region for text.
  // They must be null or set together.
  if ((data_region_base == 0) != (text_region_base == 0)) return 0;

  task_t *task = Alloc_Task();
  if (task == 0) return 0;

  Init_Task(task, task_start_id++, name, entry, param, privilege,
            text_region_base, text_region_size_field, data_region_base,
            data_region_size_field);
  return Finish_Task_Create(task);
}

#endif

tid_t Task_Create(const char *name, void (*entry)(void *param), void *param,
                  enum task_privilege privilege) {
#ifdef USE_MPU
  // Create a monolithic task.
  return Task_Create_With_Region(name, entry, param, privilege, 0, 0, 0, 0);
#else
  if (name == 0 || entry == 0 || (privilege != T_USER && privilege != T_KERNEL))
    return 0;

  task_t *task = Alloc_Task();
  if (task == 0) return 0;

  Init_Task(task, task_start_id++, name, entry, param, privilege);
  return Finish_Task_Create(task);
#endif
}

// The single core can have only one replacement pending between the request
// and PendSV. Keep the arguments off the stack that Init_Task will overwrite.
static struct {
  task_t *caller;
  char name[TASK_NAME_MAX_SIZE];
  void (*entry)(void *);
  void *param;
  enum task_privilege privilege;
} replacement;

eos_err_code_t Task_Replace(const char *name, void (*entry)(void *param),
                            void *param, enum task_privilege privilege) {
  if (!name || !entry || (privilege != T_USER && privilege != T_KERNEL))
    return EOS_ERR_INVALID_ARGUMENT;

  task_t *task = Get_Current_Task();
  if (!task || task->state != T_RUNNING || task->privilege != T_KERNEL)
    return EOS_ERR_NOT_PERMITTED;

  critical_state_t state = Enter_Critical();
  if (replacement.caller) {
    Exit_Critical(state);
    return EOS_ERR_BUSY;
  }

  strlcpy(replacement.name, name, sizeof(replacement.name));
  replacement.entry = entry;
  replacement.param = param;
  replacement.privilege = privilege;
  replacement.caller = task;
  pPend_Task_Switch();
  Exit_Critical(state);

  // PendSV discards this context. Never continue in the old entry point.
  for (;;) {
  }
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
  task->state = T_ZOMBIE;
  Reaper_Task_Enqueue(task);
  Exit_Critical(state);
  return tid;
}

void Task_Free(task_t *task) {
  if (!task) return;

  critical_state_t state = Enter_Critical();
  if (task->state == T_UNUSED) {
    Exit_Critical(state);
    return;
  }

  task->state = T_UNUSED;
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
  // PendSV has saved the old PSP and is running on the handler stack.
  // Rebuild the caller's frame here so the save cannot overwrite its new SP.
  if (replacement.caller) {
    task_t *task = replacement.caller;
    replacement.caller = 0;
    if (task == current_task && task->state == T_RUNNING) {
#ifdef USE_MPU
      Init_Task(task, task->tid, replacement.name, replacement.entry,
                replacement.param, replacement.privilege, 0, 0, 0, 0);
#else
      Init_Task(task, task->tid, replacement.name, replacement.entry,
                replacement.param, replacement.privilege);
#endif
      task->state = T_RUNNING;
      Exit_Critical(state);
      return;
    }
  }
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
