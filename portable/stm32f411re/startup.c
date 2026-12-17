#include <stdint.h>

#include "kernel/kassert.h"
#include "mpu.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "util/string.h"

extern int main(void);
extern void PendSV_Handler(void);
extern void SVC_Handler(void);
extern int pSystem_Clock_Config(void);
extern int pUART_Init(void);
extern void SysTick_Handler(void);
extern void HardFault_Handler(void);
extern void MemFault_Handler(void);
extern void DMA2_Stream2_IRQHandler(void);
extern void DMA2_Stream7_IRQHandler(void);
extern void DMA1_Stream5_IRQHandler(void);
extern void DMA1_Stream6_IRQHandler(void);
extern void USART1_IRQHandler(void);
extern void USART2_IRQHandler(void);

extern char _estack;

extern uint32_t _sikerneldata;
extern uint32_t _siuserdata;

extern uint32_t _kernel_sdata;
extern uint32_t _kernel_edata;
extern uint32_t _user_sdata;
extern uint32_t _user_edata;

extern uint32_t __kernel_bss_start__;
extern uint32_t __kernel_bss_end__;
extern uint32_t __user_bss_start__;
extern uint32_t __user_bss_end__;

extern uint32_t __boot_text_start;
extern uint32_t __boot_text_end;

extern uint32_t __kernel_text_start;
extern uint32_t __kernel_text_end;
extern uint32_t __kernel_ram_start;
extern uint32_t __kernel_ram_end;

extern uint32_t __user_text_start;
extern uint32_t __user_text_end;
extern uint32_t __shared_text_start;
extern uint32_t __shared_text_end;
extern uint32_t __user_text_load_start;
extern uint32_t __user_text_load_end;
extern uint32_t __user_ram_start;
extern uint32_t __user_ram_end;

extern uint32_t __periph_start;
extern uint32_t __periph_end;
extern uint32_t __priv_periph_start;
extern uint32_t __priv_periph_end;

static void GPIO_Init(void) {
  GPIO_InitTypeDef gpio_init_struct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();

  gpio_init_struct.Pin = GPIO_PIN_5;
  gpio_init_struct.Mode = GPIO_MODE_OUTPUT_PP;
  gpio_init_struct.Pull = GPIO_NOPULL;
  gpio_init_struct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &gpio_init_struct);
}

void pToggle_LED(void) { HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5); }

void Init_MPU(void) {
  SCB->SHCSR |= (SCB_SHCSR_BUSFAULTENA_Msk | SCB_SHCSR_USGFAULTENA_Msk |
                 SCB_SHCSR_MEMFAULTENA_Msk);

  HAL_MPU_Disable();

  // Static regions: boot area, the whole kernel text and the RAM areas.
  Mpu_Set_Region(MPU_REGION_BOOT, (uint32_t)&__boot_text_start, MPU_BOOT_RASR);
  Mpu_Set_Region(MPU_REGION_KERNEL_TEXT, (uint32_t)&__kernel_text_start,
                 MPU_KERNEL_TEXT_RASR);
  Mpu_Set_Region(MPU_REGION_KERNEL_RAM, (uint32_t)&__kernel_ram_start,
                 MPU_KERNEL_RAM_RASR);
  Mpu_Set_Region(MPU_REGION_USER_RAM, (uint32_t)&__user_ram_start,
                 MPU_USER_RAM_RASR);

  // Public user API lives at the beginning of FLASH_USER. Keep this region
  // static so it stays accessible when a task gets its own executable region.
  Mpu_Set_Region(MPU_REGION_SHARED, (uint32_t)&__shared_text_start,
                 MPU_SHARED_TEXT_RASR);

  // Initially the whole user text area is mapped. The kernel text is already
  // covered by MPU_REGION_KERNEL_TEXT. pSet_Current_Task_Context() replaces
  // these regions with the current task's executable region on every switch.
  // Peripherals are accessible to privileged tasks through the default memory
  // map and stay inaccessible to unprivileged tasks.
  Mpu_Set_Region(MPU_REGION_TASK0, (uint32_t)&__user_text_start,
                 MPU_USER_TEXT_LOW_RASR);
  Mpu_Set_Region(MPU_REGION_TASK1,
                 (uint32_t)&__user_text_start + MPU_USER_TEXT_LOW_SIZE,
                 MPU_USER_TEXT_HIGH_RASR);

  SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk;
  __DSB();
  __ISB();

  HAL_MPU_Enable(MPU_PRIVILEGED_DEFAULT);
}

void Reset_Handler() {
  // NOLINTBEGIN(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
  memcpy(&_kernel_sdata, &_sikerneldata,
         (char*)&_kernel_edata - (char*)&_kernel_sdata);
  memcpy(&_user_sdata, &_siuserdata, (char*)&_user_edata - (char*)&_user_sdata);
  memset(&__kernel_bss_start__, 0,
         (char*)&__kernel_bss_end__ - (char*)&__kernel_bss_start__);
  memset(&__user_bss_start__, 0,
         (char*)&__user_bss_end__ - (char*)&__user_bss_start__);
  // NOLINTEND(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)

  kassert(HAL_Init() == HAL_OK);
  GPIO_Init();
  kassert(pSystem_Clock_Config());
  kassert(pUART_Init());
  Init_MPU();

  main();
  while (1);
}

__attribute__((section(".isr_vector"))) const uint32_t* isr_vector[101] = {
    [0] = (uint32_t*)&_estack,
    [1] = (uint32_t*)Reset_Handler,
    [4] = (uint32_t*)MemFault_Handler,
    [3] = (uint32_t*)HardFault_Handler,
    [11] = (uint32_t*)SVC_Handler,
    [14] = (uint32_t*)PendSV_Handler,
    [15] = (uint32_t*)SysTick_Handler,
    [32] = (uint32_t*)DMA1_Stream5_IRQHandler,
    [33] = (uint32_t*)DMA1_Stream6_IRQHandler,
    [53] = (uint32_t*)USART1_IRQHandler,
    [54] = (uint32_t*)USART2_IRQHandler,
    [74] = (uint32_t*)DMA2_Stream2_IRQHandler,
    [86] = (uint32_t*)DMA2_Stream7_IRQHandler,

};
