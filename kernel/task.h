#ifndef TASK_H
#define TASK_H

#include <stddef.h>
#include <stdint.h>

#include "portable/kernel_config.h"
#include "typedefs.h"

#ifdef USE_MPU
#include PORTABLE_MPU_CONFIG_HEADER
#endif

/*
  T_UNUSED - task slot is free and can be reused.
  T_READY - task is ready to execute.
  T_RUNNING - this is the current task.
  T_WAITING - task is sleeping and can be awakened by Wakeup().
  T_BLOCKED - task is waiting for an event or another task.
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

// Context-switch assembly reads the saved stack address at offset zero.
typedef struct task {
  // Private members of the task_t struct.
  // These should only be accessed by the task itself or the kernel.
  uintptr_t sp;
#ifdef USE_MPU
  mpu_regions_t regions;
#else
  uintptr_t stack_top;  // Initial stack pointer before context initialization.
#endif
  enum task_privilege privilege;
  task_entry_t entry;
  char name[TASK_NAME_MAX_SIZE];
#ifdef USE_MPU

  // These values must be precomputed for faster context switching.
  // Platform dependent computation used when changing regions.
  mpu_config_t text;
  mpu_config_t data;
  mpu_config_t stack_guard;
#endif

  // Public memebers of the task_t struct.
  // These can be accessed by other tasks
  // so to access them need to lock task_mutex or disable interrupts.
  enum task_state state;
  mutex_t task_mutex;  // Mutex to access task data
  union {
    uint32_t wakeup_time;      // T_WAITING
    struct task *wait_target;  // T_BLOCKED with no event
  };
  list_t wait_node;  // value points to the event while queued, otherwise NULL.
  list_t *waiters_list_root;  // Tasks waiting for this TID to exit.
  event_wait_bits_t wait_mask;
  event_flag_bits_t wait_flags;
  tid_t tid;
} task_t;

static inline uintptr_t Task_Stack_Top(const task_t *task) {
#ifdef USE_MPU
  return task->regions.stack.base + task->regions.stack.size;
#else
  return task->stack_top;
#endif
}

tid_t Task_Create(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege);

#ifdef USE_MPU
// NULL text and data together inherit the current task's configurations.
// NULL stack selects a fresh static stack. An explicit stack must be private
// to the new task, with GUARD_REGION_SIZE bytes reserved immediately below it.
tid_t Task_Create_With_Region(const char *name, task_entry_t entry, void *param,
                              enum task_privilege privilege,
                              const region_t *text, const region_t *data,
                              const region_t *stack);
#endif

// Replace the current task while preserving its slot and TID.
// Privilege elevation from T_USER to T_KERNEL is prohibited.
// Must be called from the Execute syscall handler.
// Both kernel and user tasks resume through exception return.
// The name is copied. param must remain valid after the old stack is discarded.
void Task_Replace(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege);

// Fault-only deletion. Marks the task as a zombie and queues it for the reaper,
// because a faulting task cannot safely release its own stack and resources.
// Returns the task TID, or 0 if the task cannot be deleted.
tid_t Task_Fault_Delete(task_t *task);

// Kernel tasks call Task_Wait from Thread mode with interrupts enabled.
// The Wait SVC also calls this function. In Handler mode the switch is
// deferred until exception return, so the handler must return promptly.
// A zombie remains a wait target until the reaper calls Task_Free.
// Task_Replace preserves the TID and the list of tasks waiting for it.
// See Wait in user/syscall.h for return codes.
eos_err_code_t Task_Wait(tid_t tid);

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
