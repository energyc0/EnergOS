#include "task.h"

#include <stdint.h>

#include "kassert.h"
#include "kernel/fd.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "portable/uart.h"
#include "sync.h"
#include "uart_queue.h"

uint32_t kernel_tasks_stack[NTASKS][TASK_STACK_SIZE];
__attribute__((
    section(".user_bss"))) uint32_t user_tasks_stack[NTASKS][TASK_STACK_SIZE];

// Mutex to access tasks[], task_count, current_task and task_start_id
mutex_t tasks_mutex = MUTEX_INIT();
// Need to lock tasks_mutex before using
task_t tasks[NTASKS] = {};
// Need to lock tasks_mutex before using
uint32_t task_count = 0;
// Need to lock tasks_mutex before using
uint32_t task_start_id = 1;
// Need to lock tasks_mutex before using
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
      Kernel_Mutex_Lock(&tasks[i].task_mutex);
      if (tasks[i].state == T_WAITING && tasks[i].wakeup_time < pGet_Tick()) {
        tasks[i].state = T_READY;
      }
      Kernel_Mutex_Unlock(&tasks[i].task_mutex);
    }
    Kernel_Mutex_Unlock(&tasks_mutex);
    pPend_Task_Switch();
  }
}

void Kernel_Print_Tasks(void) {
  Kernel_Mutex_Lock(&tasks_mutex);
  for (int i = 0; i < NTASKS; i++) {
    Kernel_Mutex_Lock(&tasks[i].task_mutex);
    if (tasks[i].state != T_UNUSED) {
      pUART_Send_String((const uint8_t *)"Task name: ");
      pUART_Send_String((const uint8_t *)tasks[i].name);
      pUART_Send_String((const uint8_t *)" ,TID: ");
      pUART_Send_Int(tasks[i].tid);
      pUART_Send_String((const uint8_t *)" , state: ");
      switch (tasks[i].state) {
        case T_READY:
          pUART_Send_String((const uint8_t *)"READY");
          break;
        case T_RUNNING:
          pUART_Send_String((const uint8_t *)"RUNNING");
          break;
        case T_WAITING:
          pUART_Send_String((const uint8_t *)"WAITING");
          break;
        case T_BLOCKED:
          pUART_Send_String((const uint8_t *)"BLOCKED");
          break;
        default:
          Panic("Undefined task state");
      }
      pUART_Send_String((const uint8_t *)"\r\n");
    }
    Kernel_Mutex_Unlock(&tasks[i].task_mutex);
  }
  Kernel_Mutex_Unlock(&tasks_mutex);
}

// Initialize the task variable and return its index in task table
static task_t *Find_Free_Task(void) {
  for (uint32_t i = 0; i < NTASKS; i++) {
    if (tasks[i].state == T_UNUSED) {
      return &tasks[i];
    }
  }
  return 0;
}

void Init_Task(task_t *task, uint32_t tid, const char *name,
               void (*entry)(void *param), void *param,
               enum task_privilege privilege) {
  uint32_t task_idx = task - tasks;
  uint32_t *task_stack;
  if (privilege == T_KERNEL)
    task_stack = kernel_tasks_stack[task_idx] + TASK_STACK_SIZE - 1;
  else
    task_stack = user_tasks_stack[task_idx] + TASK_STACK_SIZE - 1;
  task->entry = entry;
  task->sp = pTask_Stack_Init(task_stack, entry, param);
  task->name = name;
  task->tid = tid;
  task->state = T_READY;
  task->privilege = privilege;
  task->wait_node.value = 0;
  task->wait_node.next = 0;
  task->wait_mask = 0;
  task->wakeup_time = 0;
}

uint32_t Task_Create(const char *name, void (*entry)(void *param), void *param,
                     enum task_privilege privilege) {
  if (name == 0 || entry == 0 || (privilege != T_USER && privilege != T_KERNEL))
    return 0;

  Kernel_Mutex_Lock(&tasks_mutex);
  task_t *task = Find_Free_Task();
  if (task == 0) {
    Kernel_Mutex_Unlock(&tasks_mutex);
    return 0;
  }

  Kernel_Mutex_Lock(&task->task_mutex);
  Init_Task(task, task_start_id++, name, entry, param, privilege);
  task_count++;
  uint32_t ret = task->tid;
  Kernel_Mutex_Unlock(&task->task_mutex);
  Kernel_Mutex_Unlock(&tasks_mutex);
  return ret;
}

void Task_Delete(task_t *task) {
  if (task) {
    uint32_t irq_state = pIRQ_Save();
    task->state = T_UNUSED;
    task_count--;
    pIRQ_Restore(irq_state);
  }
}

void Scheduler_Switch(void) {
  // PendSV cannot wait on a mutex held by the task it just preempted.
  if (Kernel_Mutex_Try_Lock(&tasks_mutex) != S_SUCCESS) return;
  if (task_count == 0) {
    Kernel_Mutex_Unlock(&tasks_mutex);
    return;
  }

  uint32_t start = current_task ? ((current_task - tasks + 1) % NTASKS) : 0;
  for (uint32_t i = 0; i < NTASKS; i++) {
    uint32_t idx = (start + i) % NTASKS;
    if (tasks[idx].state == T_UNUSED) continue;

    Kernel_Mutex_Lock(&tasks[idx].task_mutex);
    if (tasks[idx].state == T_READY) {
      task_t *next_task = &tasks[idx];
      if (current_task && current_task->state == T_RUNNING)
        current_task->state = T_READY;
      next_task->state = T_RUNNING;

      uint32_t irq_state = pIRQ_Save();
      Kernel_Mutex_Unlock(&next_task->task_mutex);
      Kernel_Mutex_Unlock(&tasks_mutex);
      current_task = next_task;
      pIRQ_Restore(irq_state);
      return;
    }
    Kernel_Mutex_Unlock(&tasks[idx].task_mutex);
  }
  Kernel_Mutex_Unlock(&tasks_mutex);
}

void Scheduler_Start(void) {
  Init_Fd_Table();
  Task_Create("Idle_Task", Idle_Task, 0, T_KERNEL);
  Task_Create("Alarm_Task", Alarm_Task, 0, T_KERNEL);
  Uart_Queue_Init();
  pDisable_IRQ();
  pScheduler_Init();
  current_task = &tasks[0];
  current_task->state = T_RUNNING;
  pEnable_IRQ();
  // Pick the first task
  pStart_First_Task();
}

task_t *Get_Task(uint32_t tid) {
  for (uint32_t i = 0; i < NTASKS; i++) {
    if (tasks[i].tid == tid) return &tasks[i];
  }
  return 0;
}

task_t *Get_Current_Task(void) { return current_task; }