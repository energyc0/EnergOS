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

  // Static regions: boot area and the shared public user API. Kernel and user
  // text/RAM mappings are installed on every context switch.
  Mpu_Set_Region(MPU_REGION_BOOT, (uint32_t)&__boot_text_start, MPU_BOOT_RASR);
  Mpu_Set_Region(MPU_REGION_SHARED, (uint32_t)&__shared_text_start,
                 MPU_SHARED_TEXT_RASR);

  // Leave task regions disabled until pSet_Current_Task_Context() configures
  // the first task. Privileged boot code uses the default memory map.
  Mpu_Set_Region(MPU_REGION_TASK_TEXT, 0u, 0u);
  Mpu_Set_Region(MPU_REGION_TASK_DATA, 0u, 0u);

  SCB->SHCSR |= SCB_SHCSR_MEMFAULTENA_Msk;
  __DSB();
  __ISB();

  // MPU_PRIVILEGED_DEFAULT sets MPU_CTRL.PRIVDEFENA. Privileged code
  // (interrupt handlers and kernel tasks) uses the architecture default memory
  // map for addresses not covered by an enabled region, while unprivileged
  // user tasks can only access explicitly mapped regions. Enabled regions
  // still override the default map for both. This is why kernel text/RAM are
  // mapped only when a kernel task runs, and handlers can still execute and
  // access kernel memory while a user task is active.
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
