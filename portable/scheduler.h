#ifndef PORTABLE_SCHEDULER_H
#define PORTABLE_SCHEDULER_H

#include <stddef.h>
#include <stdint.h>
#include "kernel/typedefs.h"
#include "kernel_config.h"

#include "kernel/task.h"

// Convert a validated text address to a callable task entry.
task_entry_t pGet_Text_Entry(uintptr_t entry);

// Validate the task entry point for the target architecture.
int pTask_Entry_Is_Valid(task_entry_t entry);

#ifndef USE_MPU
// Must initialize stack of the starting task and set stack_canary,
// returns new stack top.
uintptr_t pTask_Stack_Init(uintptr_t stack_address, task_entry_t task_entry,
                           void *param, enum task_privilege privilege,
                           uint32_t stack_canary);

#else
uintptr_t pTask_Stack_Init(uintptr_t stack_address, task_entry_t task_entry,
                           void *param, enum task_privilege privilege,
                           const mpu_config_t *data);
#endif

// Build a complete task context, reset MSP and resume the new task.
// Must be called from the SVC handler.
// Used when replacing a task with one another.
_Noreturn void pTask_Stack_Replace(uintptr_t stack_top, task_entry_t entry,
                                   void *param, enum task_privilege privilege);

// Apply the current task's MPU configuration and privilege level.
void pSet_Current_Task_Context(void);

void pScheduler_Init(void);
void pStart_First_Task(void);
// Jumps to the current task. It is used at the beginning and at fault handlers.
void pJump_Task(void);

// High-priority task switch, used by the kernel to switch tasks
void pPend_Task_Switch(void);

#ifdef USE_MPU
// Temporary privileged view of static user RAM installed in the task data
// region while privileged code running in a kernel task context touches user
// objects. Use pMpu_Close_User_RAM() to restore the saved region state.

mpu_config_t pMpu_Open_User_RAM(void);
void pMpu_Close_User_RAM(mpu_config_t state);

#endif
#endif
