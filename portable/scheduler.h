#ifndef PORTABLE_SCHEDULER_H
#define PORTABLE_SCHEDULER_H

#include <stddef.h>
#include <stdint.h>
#include "kernel_config.h"

#include "kernel/task.h"

// Validate the task entry point for the target architecture.
int pTask_Entry_Is_Valid(void (*entry)(void *param));

#ifndef USE_MPU
// Must initialize stack of the starting task and set stack_canary,
// returns new stack top.
uint32_t *pTask_Stack_Init(uint32_t *stack_top, void (*task_entry)(void *param),
                           void *param, enum task_privilege privilege,
                           uint32_t stack_canary);

#else
uint32_t *pTask_Stack_Init(uint32_t *stack_top, void (*task_entry)(void *param),
                           void *param, enum task_privilege privilege);
#endif

// Build a complete task context, reset MSP and resume the new task.
// Must be called from the SVC handler.
// Used when replacing a task with one another.
_Noreturn void pTask_Stack_Replace(uint32_t *stack_top,
                                   void (*entry)(void *param), void *param,
                                   enum task_privilege privilege);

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
typedef struct {
  uint32_t base;
  uint32_t size;
} pMpu_Region_State_t;

pMpu_Region_State_t pMpu_Open_User_RAM(void);
void pMpu_Close_User_RAM(pMpu_Region_State_t state);

// Convert size of the region into bitfield for MPU register.
// So we do not have to compute it in the context switch function.
uint32_t pMpu_Size_Field(size_t);
#endif
#endif
