#ifndef TASK_H
#define TASK_H

#include <stddef.h>
#include <stdint.h>

#include "portable/kernel_config.h"
#include "typedefs.h"
/*
  T_UNUSED - task slot is free and can be reused.
  T_READY - task is ready to execute.
  T_RUNNING - this is the current task.
  T_WAITING - task is sleeping and can be awakened by Wakeup().
  T_BLOCKED - task is blocked by a sync primitive.
  T_ZOMBIE - task has been deleted and waits for the reaper to free it.
*/
enum task_state {
  T_UNUSED,
  T_READY,
  T_RUNNING,
  T_WAITING,
  T_BLOCKED,
  T_ZOMBIE
};

// The first member of the struct task is the stack pointer,
// so we can cast a task_t* to a uint32_t* and get the stack pointer
typedef struct task {
  // Private members of the task_t struct.
  // These should only be accessed by the task itself or the kernel.
  uint32_t *sp;
  uint32_t *stack_top;  // Initial stack pointer before context initialization.
  enum task_privilege privilege;
  void (*entry)(void *param);
  char name[TASK_NAME_MAX_SIZE];
#ifdef USE_MPU
  uint32_t *guard_base;

  // Region bases may be null, then configure to all user or kernel space.
  // Else configure to text_region_base/text_region_size_field and
  // data_region_base/data_region_size_field.

  uint32_t *text_region_base;
  uint32_t *data_region_base;
  // These values must be precomputed for faster context switching.
  // Platform dependent computation used when changing regions.
  size_t text_region_size_field;
  size_t data_region_size_field;
#endif

  // Public memebers of the task_t struct.
  // These can be accessed by other tasks
  // so to access them need to lock task_mutex or disable interrupts.
  enum task_state state;
  mutex_t task_mutex;    // Mutex to access task data
  uint32_t wakeup_time;  // Time when the task should wake up, in milliseconds
  list_t wait_node;
  event_t *wait_event;  // Event whose wait queue contains wait_node, or NULL
  event_wait_bits_t wait_mask;
  event_flag_bits_t wait_flags;
  tid_t tid;
} task_t;

tid_t Task_Create(const char *name, void (*entry)(void *param), void *param,
                  enum task_privilege privilege);

#ifdef USE_MPU
tid_t Task_Create_With_Region(const char *name, void (*entry)(void *param),
                              void *param, enum task_privilege privilege,
                              uint32_t *text_region_base,
                              size_t text_region_size_field,
                              uint32_t *data_region_base,
                              size_t data_region_size_field);
#endif

// Replace the current task without changing its privilege, slot or TID.
// Kernel tasks must call this function in Thread mode with interrupts enabled.
// User task replacement must be initiated through SVC.
// On success, kernel tasks jump directly to the new entry point,
// while user tasks resume through exception return.
// The name is copied. param must remain valid after the old stack is discarded.
void Task_Replace(const char *name, void (*entry)(void *param), void *param,
                  enum task_privilege privilege);

// Fault-only deletion. Marks the task as a zombie and queues it for the reaper,
// because a faulting task cannot safely release its own stack and resources.
// Returns the task TID, or 0 if the task cannot be deleted.
tid_t Task_Fault_Delete(task_t *task);

// Ordinary task release. Marks the slot T_UNUSED, decrements task_count and
// frees non-current slots immediately. The current task's slot is freed by the
// scheduler after the context switch.
void Task_Free(task_t *task);

// Release scheduler mutexes left behind by a dead task. Called by the reaper.
void Task_Release_Scheduler_Locks(task_t *task);

void Kernel_Print_Tasks(void);

// Sleep until somebody calls wakeup
void Task_Sleep(void);

// Sleep the current task for the requested number of ticks.
void Kernel_Task_Sleep(uint32_t ticks);

void Scheduler_Start(void);

// Must be used in critical block (use synchronization primitives)
task_t *Get_Task(tid_t tid);

task_t *Get_Current_Task(void);

// TID of the current task, or 0 when there is no current task (early boot).
tid_t Get_Current_Tid(void);

// A task slot can be reused with a new TID, so checking the owner's state is
// not enough. Get_Task() returns the zombie, an unused slot, or NULL when the
// TID no longer exists, which makes the dead-owner detection survive reuse.
int Is_Owner_Gone(tid_t tid);

// Exit in kernelspace
void Kernel_Exit();

#endif