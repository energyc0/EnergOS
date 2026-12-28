#include "kernel/task.h"

#include <stdint.h>

#include "kernel_config.h"
#include "mpu.h"
#include "portable_config.h"
#include "scheduler.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "user/syscall.h"

extern void Zombie_Task(void);

task_entry_t pGet_Text_Entry(uintptr_t entry) {
  return (task_entry_t)(entry | 1u);
}

int pTask_Entry_Is_Valid(task_entry_t entry) {
  // TODO: Validate the entry against the task's executable MPU region.
  return ((uintptr_t)entry & 1u) != 0;
}

#ifndef USE_MPU
uintptr_t pTask_Stack_Init(uintptr_t stack_address, task_entry_t task_entry,
                           void *param, enum task_privilege privilege,
                           uint32_t stack_canary) {
  uint32_t *stack_top = (uint32_t *)stack_address;
  // Set stack canary
  stack_top -= STACK_CANARY_TIMES;
  for (uint32_t i = 0; i < STACK_CANARY_TIMES; i++) stack_top[i] = stack_canary;
#else
uintptr_t pTask_Stack_Init(uintptr_t stack_address, task_entry_t task_entry,
                           void *param, enum task_privilege privilege,
                           const mpu_config_t *data) {
  uint32_t *stack_top = (uint32_t *)stack_address;
#endif

#ifdef USE_MPU
  // The target stack may be outside the current task's DATA mapping.
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  mpu_config_t saved = pMpu_Open_Data(data);
#endif

  // Create exception frame
  stack_top -= 8;
  stack_top[7] = 0x1000000;             // xPSR, enable Thumb mode, 24 bit = 1
  stack_top[6] = (uint32_t)task_entry;  // PC
  stack_top[5] =
      (uint32_t)(privilege == T_USER ? Exit
                                     : Kernel_Exit);  // Return address of task
  stack_top[4] = 0;                                   // R12
  stack_top[3] = 0;                                   // R3
  stack_top[2] = 0;                                   // R2
  stack_top[1] = 0;                                   // R1
  stack_top[0] = (uint32_t)param;                     // R0
  *(--stack_top) = 0xFFFFFFFD;  // Return to Thread mode using this task's PSP.
  stack_top -= 8;               // Reserve space for R4-R11

#ifdef USE_MPU
  pMpu_Close_User_RAM(saved);
  __set_PRIMASK(primask);
#endif

  return (uintptr_t)stack_top;
}

_Static_assert(1 << (MPU_RASR_SIZE + 1) == GUARD_REGION_SIZE,
               "Guard region size is not the same as in RASR register");

void pSet_Current_Task_Context(void) {
  task_t *task = Get_Current_Task();
  uint32_t control = 2u;  // Select PSP; privileged Thread mode is the default.

  if (task->privilege == T_USER) control |= 1u;  // drop privileges

  pMpu_Apply(&task->text, &task->data, &task->stack_guard);

  __asm volatile("msr control, %0\n\tisb" : : "r"(control) : "memory");
}

void pScheduler_Init(void) {
  // No preemtion, only subpriority
  HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_0);
  // Set the lowest priority for interrupts
  HAL_NVIC_SetPriority(PendSV_IRQn, 0b1111, 0);
  HAL_NVIC_SetPriority(SysTick_IRQn, 0b1111, 0);
  // SVC priority is the same as PendSV to disable interrupts in SVC handler.
  HAL_NVIC_SetPriority(SVCall_IRQn, 0b1111, 0);

  HAL_NVIC_EnableIRQ(PendSV_IRQn);
  HAL_NVIC_EnableIRQ(SysTick_IRQn);
}
