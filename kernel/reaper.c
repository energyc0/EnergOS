#include "reaper.h"

#include <stdint.h>

#include "fd.h"
#include "kassert.h"
#include "portable/scheduler.h"
#include "portable/uart.h"
#include "sync.h"
#include "task.h"

// Internal helper implemented in sync.c; not part of the public sync API.
void Event_Remove_Task(task_t* task);

#define REAPER_EVENT_BIT (1u << 0)
#define REAPER_QUEUE_SIZE NTASKS

static event_t reaper_event = {0};
static task_t* reaper_queue[REAPER_QUEUE_SIZE];
static uint32_t reaper_head;
static uint32_t reaper_tail;
static uint32_t reaper_count;

static task_t* Reaper_Queue_Pop(void) {
  if (reaper_count == 0) return 0;

  task_t* task = reaper_queue[reaper_head];
  reaper_queue[reaper_head] = 0;
  reaper_head = (reaper_head + 1u) % REAPER_QUEUE_SIZE;
  reaper_count--;
  return task;
}

static void Reap_Task(task_t* task) {
  if (task == 0 || task == Get_Current_Task()) return;

  // The task may have faulted while holding the scheduler mutexes.
  Task_Release_Scheduler_Locks(task);

  // A faulted task may be linked in an event wait queue. Detach it before its
  // slot is released.
#ifdef USE_MPU
  // User events live in static user RAM, which is not mapped while the kernel
  // reaper task runs.
  pMpu_Region_State_t user_ram = pMpu_Open_User_RAM();
  Event_Remove_Task(task);
  pMpu_Close_User_RAM(user_ram);
#else
  Event_Remove_Task(task);
#endif

  tid_t tid = task->tid;
  Fd_Release_Task(tid);
  for (uint32_t channel = 0; channel < UART_CHANNEL_COUNT; channel++)
    pUART_Task_Cleanup((uart_channel_t)channel, tid);

  Task_Free(task);
}

// Enqueue calls must be serialized by the caller. Pop is called only by the
// single reaper task, so the circular SPSC queue needs no internal lock.
static void Reaper_Queue_Push(task_t* task) {
  if (reaper_count < REAPER_QUEUE_SIZE) {
    reaper_queue[reaper_tail] = task;
    reaper_tail = (reaper_tail + 1u) % REAPER_QUEUE_SIZE;
    reaper_count++;
  } else {
    Reap_Task(task);
  }
}

static void Reaper_Task(void* param) {
  (void)param;

  while (1) {
    Kernel_Event_Wait(&reaper_event, REAPER_EVENT_BIT, EVENT_FLAG_CLEAR_WAKE);

    task_t* task;
    while ((task = Reaper_Queue_Pop()) != 0) Reap_Task(task);
  }
}

void Reaper_Task_Init(void) {
  kassert(Task_Create("Reaper_Task", Reaper_Task, 0, T_KERNEL) != 0);
}

void Reaper_Task_Enqueue(task_t* task) {
  if (task == 0) return;

  Reaper_Queue_Push(task);
  Kernel_Event_Signal(&reaper_event, REAPER_EVENT_BIT,
                      EVENT_SIGNAL_FLAG_WAKE_ONE);
}
