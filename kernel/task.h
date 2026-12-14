#ifndef TASK_H
#define TASK_H

#include <stddef.h>
#include <stdint.h>

#include "portable/kernel_config.h"
#include "typedefs.h"
/*
  T_UNUSED - task is not initialized.
  T_READY - task is ready to execute.
  T_RUNNING - this is the current task.
  T_WAITING - task is sleeping and can be awakened by Wakeup().
  T_BLOCKED - task is blocked by a sync primitive.
*/
enum task_state { T_UNUSED, T_READY, T_RUNNING, T_WAITING, T_BLOCKED };

enum task_privilege { T_USER, T_KERNEL };

// The first member of the struct task is the stack pointer,
// so we can cast a task_t* to a uint32_t* and get the stack pointer
typedef struct task {
  // Private members of the task_t struct.
  // These should only be accessed by the task itself or the kernel.
  uint32_t *sp;
  enum task_privilege privilege;
  void (*entry)(void *param);
  char name[TASK_NAME_MAX_SIZE];
#ifdef USE_MPU
  uint32_t *guard_base;

  // Region base may be null, then configure to all user or kernel space.
  // Else configure to the region_base base and region_size size.

  uint32_t *region_base;
  size_t region_size;
#endif

  // Public memebers of the task_t struct.
  // These can be accessed by other tasks
  // so to access them need to lock task_mutex or disable interrupts.
  enum task_state state;
  mutex_t task_mutex;    // Mutex to access task data
  uint32_t wakeup_time;  // Time when the task should wake up, in milliseconds
  list_t wait_node;
  event_wait_bits_t wait_mask;
  event_flag_bits_t wait_flags;
  uint32_t tid;
} task_t;

// Kernel-only constructor. Unprivileged callers should use Create(), which
// always creates a user task.
// Creates task and returns its id
// Valid tid is a value more than 0
// Return 0 on error
// param is passed unchanged; its storage must remain valid while the task uses
// it.
uint32_t Task_Create(const char *name, void (*entry)(void *param), void *param,
                     enum task_privilege privilege);

// Deletes the task and returns its TID, or 0 if it cannot be deleted.
uint32_t Task_Delete(task_t *task);

void Kernel_Print_Tasks(void);

// Sleep until somebody calls wakeup
void Task_Sleep(void);

// Sleep the current task for the requested number of ticks.
void Kernel_Task_Sleep(uint32_t ticks);

void Scheduler_Start(void);

// Must be used in critical block (use synchronization primitives)
task_t *Get_Task(uint32_t tid);

task_t *Get_Current_Task(void);

#endif