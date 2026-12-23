#include <stdint.h>

#include "kernel/task.h"
#include "memory_map.h"
#include "mpu.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "portable/syscall.h"
#include "test_support.h"
#include "test_port.h"
#include "user/syscall.h"
#include "stm32f411xe.h"

static void Test_Entry(void *param) { (void)param; }
extern void pSet_Current_Task_Context(void);
static task_t *test_current_task;
static task_t privilege_test_task;
static uint32_t previous_control;
static uint32_t kernel_control;
static uint32_t user_control;

task_t *Get_Current_Task(void) { return test_current_task; }

void Exit(void) {}
void Kernel_Exit(void) {}

static void Test_Task_Stack_Frame(void) {
  uint32_t task_stack[32];
  uint32_t argument = 0x12345678;
  uint32_t *stack_top = &task_stack[31];
  uint32_t *saved_sp =
      pTask_Stack_Init(stack_top, Test_Entry, &argument, T_USER);
  uint32_t *exception_frame = saved_sp + 9;

  TEST_CHECK(saved_sp == &task_stack[14]);
  TEST_CHECK(saved_sp[8] == 0xFFFFFFFD);
  TEST_CHECK(exception_frame[1] == 0);
  TEST_CHECK(exception_frame[0] == (uint32_t)&argument);
  TEST_CHECK(exception_frame[2] == 0);
  TEST_CHECK(exception_frame[3] == 0);
  TEST_CHECK(exception_frame[4] == 0);
  TEST_CHECK(exception_frame[5] == (uint32_t)Exit);
  TEST_CHECK(exception_frame[6] == (uint32_t)Test_Entry);
  TEST_CHECK(exception_frame[7] == 0x01000000);

  for (uint32_t i = 0; i < 8; i++) {
    TEST_CHECK(saved_sp[i] == 0);
  }
}

static uint32_t Read_Primask(void) {
  uint32_t value;
  __asm volatile("mrs %0, primask" : "=r"(value));
  return value;
}

static void Test_Irq_Save_Restore(void) {
  uint32_t previous = pIRQ_Save();
  TEST_CHECK((previous & 1u) == 0);
  TEST_CHECK((Read_Primask() & 1u) == 1);
  pIRQ_Restore(previous);
  TEST_CHECK((Read_Primask() & 1u) == 0);

  pDisable_IRQ();
  TEST_CHECK((Read_Primask() & 1u) == 1);
  uint32_t nested = pIRQ_Save();
  TEST_CHECK((nested & 1u) == 1);
  pIRQ_Restore(nested);
  TEST_CHECK((Read_Primask() & 1u) == 1);
  pEnable_IRQ();
  TEST_CHECK((Read_Primask() & 1u) == 0);
}

static uint32_t Read_Control(void) {
  uint32_t value;
  __asm volatile("mrs %0, control" : "=r"(value));
  return value;
}

static void Write_Control(uint32_t value) {
  __asm volatile("msr control, %0\n\tisb" : : "r"(value) : "memory");
}

static uint32_t Region_Attributes(uint32_t region) {
  MPU->RNR = region;
  return MPU->RASR;
}

static void Test_Ramfunc_SVC(test_svc_frame_t *frame) {
  (void)frame;
  task_t loader = {
      .privilege = T_KERNEL,
      .text_region_base = (uint32_t *)ENERGOS_RAMFUNC_KERNEL_BASE,
      .text_region_size_field = pMpu_Size_Field(ENERGOS_RAMFUNC_KERNEL_SIZE),
      .data_region_base = (uint32_t *)ENERGOS_SRAM_BASE,
      .data_region_size_field = pMpu_Size_Field(ENERGOS_SRAM_KERNEL_SIZE),
      .guard_base =
          (uint32_t *)(ENERGOS_RAMFUNC_KERNEL_BASE - GUARD_REGION_SIZE),
  };
  test_current_task = &loader;
  // Thumb: movs r0, #42; bx lr. No Flash controller access in QEMU.
  *loader.text_region_base = 0x4770202Au;
  Mpu_Set_Region(MPU_REGION_KERNEL_RAM, ENERGOS_SRAM_BASE, MPU_KERNEL_RAM_RASR);
  pSet_Current_Task_Context();
  TEST_CHECK(Region_Attributes(4) == MPU_KERNEL_RAM_RASR);
  TEST_CHECK(Region_Attributes(5) ==
             MPU_RASR_VALUE(loader.text_region_size_field, MPU_AP_PRIV_RO, 0u));
  TEST_CHECK((MPU->RBAR & MPU_RBAR_ADDR_Msk) == ENERGOS_RAMFUNC_KERNEL_BASE);

  // The QEMU harness uses the default map for its own code and MSP.
  MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
  __DSB();
  __ISB();
  uint32_t (*probe)(void) =
      (uint32_t (*)(void))(ENERGOS_RAMFUNC_KERNEL_BASE | 1u);
  uint32_t result = probe();
  loader.text_region_base = loader.data_region_base = 0;
  loader.text_region_size_field = loader.data_region_size_field = 0;
  pSet_Current_Task_Context();
  TEST_CHECK(Region_Attributes(4) == 0 && Region_Attributes(5) == 0);
  TEST_CHECK(Region_Attributes(2) == MPU_KERNEL_RAM_RASR);
  MPU->CTRL = 0;
  __DSB();
  __ISB();
  Write_Control(previous_control);
  test_current_task = 0;
  TEST_CHECK(result == 42);
}

static void Test_Privilege_SVC(test_svc_frame_t *frame) {
  (void)frame;
  test_current_task = &privilege_test_task;

  privilege_test_task.privilege = T_KERNEL;
  pSet_Current_Task_Context();
  kernel_control = Read_Control();

  privilege_test_task.privilege = T_USER;
  pSet_Current_Task_Context();
  user_control = Read_Control();

  Write_Control(previous_control);
}

static void Test_Task_Privilege_Control(void) {
  previous_control = Read_Control();
  Test_Port_Set_SVC_Handler(Test_Ramfunc_SVC);
  pSystem_Call(0);
  Test_Port_Set_SVC_Handler(Test_Privilege_SVC);
  pSystem_Call(0);

  TEST_CHECK((kernel_control & 1u) == 0u);
  TEST_CHECK((user_control & 1u) == 1u);
  TEST_CHECK(Read_Control() == previous_control);
}

int main(void) {
  Test_Task_Stack_Frame();
  Test_Irq_Save_Restore();
  Test_Task_Privilege_Control();
  TEST_PASS("stm32f411re port tests passed");
}
