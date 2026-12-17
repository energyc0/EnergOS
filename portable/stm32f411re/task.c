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

extern uint32_t __kernel_text_start;
extern uint32_t __user_text_start;

#define MPU_GUARD_RASR MPU_RASR_VALUE(MPU_RASR_SIZE, MPU_AP_NO_ACCESS, 1u)

#ifndef USE_MPU
uint32_t *pTask_Stack_Init(uint32_t *stack_top, void (*task_entry)(void *param),
                           void *param, enum task_privilege privilege,
                           uint32_t stack_canary) {
  // Set stack canary
  stack_top -= STACK_CANARY_TIMES;
  for (uint32_t i = 0; i < STACK_CANARY_TIMES; i++) stack_top[i] = stack_canary;
#else
uint32_t *pTask_Stack_Init(uint32_t *stack_top, void (*task_entry)(void *param),
                           void *param, enum task_privilege privilege) {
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

  return stack_top;
}

_Static_assert(1 << (MPU_RASR_SIZE + 1) == GUARD_REGION_SIZE,
               "Guard region size is not the same as in RASR register");

void pSet_Current_Task_Context(void) {
  task_t *task = Get_Current_Task();
  uint32_t control = 2u;  // Select PSP; privileged Thread mode is the default.
  uint32_t region_base;
  uint32_t region_rasr;

  if (task->privilege == T_USER) control |= 1u;  // drop privileges

  // Configure the task executable region before dropping privileges.
  if (task->region_base != 0) {
    // A task-specific region (for example, a loaded executable).
    region_base = (uint32_t)task->region_base;
    region_rasr = MPU_RASR_VALUE(
        task->region_size_field,
        task->privilege == T_USER ? MPU_AP_PRIV_RO_URO : MPU_AP_PRIV_RO, 0u);
    Mpu_Set_Region(MPU_REGION_TASK1, 0u, 0u);
  } else if (task->privilege == T_KERNEL) {
    // No dedicated region: map the whole kernel text area.
    region_base = (uint32_t)&__kernel_text_start;
    region_rasr = MPU_KERNEL_TEXT_RASR;
    Mpu_Set_Region(MPU_REGION_TASK1, 0u, 0u);
  } else {
    // No dedicated region: map the whole user text area. It is split into
    // two power-of-two regions because FLASH_USER is 384 KiB.
    region_base = (uint32_t)&__user_text_start;
    region_rasr = MPU_USER_TEXT_LOW_RASR;

    Mpu_Set_Region(MPU_REGION_TASK1,
                   (uint32_t)&__user_text_start + MPU_USER_TEXT_LOW_SIZE,
                   MPU_USER_TEXT_HIGH_RASR);
  }

  Mpu_Set_Region(MPU_REGION_TASK0, region_base, region_rasr);

  // The guard region is the dedicated no-access slot directly below the task
  // stack (see Init_Task()). Region 7 has the highest priority among the MPU
  // regions.
  Mpu_Set_Region(MPU_REGION_GUARD, (uint32_t)task->guard_base, MPU_GUARD_RASR);

  __DSB();
  __ISB();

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
