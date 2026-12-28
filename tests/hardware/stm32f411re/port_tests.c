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
  const region_t ram = {ENERGOS_SRAM_BASE, ENERGOS_SRAM_KERNEL_SIZE};
  mpu_config_t data;
  TEST_CHECK(!pMpu_Set_Region(&data, &ram, MPU_ACC_PRIV_RW));
  uint32_t *saved_sp = (uint32_t *)pTask_Stack_Init(
      (uintptr_t)stack_top, Test_Entry, &argument, T_USER, &data);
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

static void Test_Slot_Stack_Frame(void) {
  const region_t slot = {ENERGOS_USER0_RAM_BASE, ENERGOS_USER0_RAM_SIZE};
  mpu_config_t saved, data;
  TEST_CHECK(!pMpu_Set_Region(&saved, &slot, MPU_ACC_NONE));
  TEST_CHECK(!pMpu_Set_Region(&data, &slot, MPU_ACC_FULL_RW));
  pMpu_Enable_Region(4, &saved);
  MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
  __DSB();
  __ISB();
  // Region 4 denies this stack until the port installs the child's DATA.
  uintptr_t top = slot.base + slot.size;
  uint32_t previous = pIRQ_Save();
  uintptr_t sp = pTask_Stack_Init(top, Test_Entry, (void *)42, T_USER, &data);
  TEST_CHECK(Read_Primask() == 1u);
  pIRQ_Restore(previous);
  TEST_CHECK(Region_Attributes(4) == saved.rasr);
  TEST_CHECK((MPU->RBAR & MPU_RBAR_ADDR_Msk) == saved.base);
  MPU->CTRL = 0;
  __DSB();
  __ISB();
  TEST_CHECK(sp == top - 17u * sizeof(uint32_t));
  TEST_CHECK(((uint32_t *)sp)[9] == 42);
  TEST_CHECK(((uint32_t *)sp)[15] == (uintptr_t)Test_Entry);
}

static void Test_Region_Encoding(void) {
  mpu_config_t config;
  region_t region = {0, 32};
  // Expected AP and XN bits for each mode, independent of enum numbering.
  static const struct {
    mpu_access_t access;
    uint32_t bits;
  } modes[] = {
      {MPU_ACC_NONE, 0x10000000u},
      {MPU_ACC_PRIV_RO, 0x15000000u},
      {MPU_ACC_PRIV_RW, 0x11000000u},
      {MPU_ACC_PRIV_RO_X, 0x05000000u},
      {MPU_ACC_PRIV_RW_X, 0x01000000u},
      {MPU_ACC_PRIV_RW_USER_RO, 0x12000000u},
      {MPU_ACC_PRIV_RW_USER_RO_X, 0x02000000u},
      {MPU_ACC_FULL_RO, 0x16000000u},
      {MPU_ACC_FULL_RW, 0x13000000u},
      {MPU_ACC_FULL_RO_X, 0x06000000u},
      {MPU_ACC_FULL_RW_X, 0x03000000u},
  };
  for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
    TEST_CHECK(pMpu_Set_Region(&config, &region, modes[i].access) ==
               EOS_ERR_OK);
    TEST_CHECK(config.base == 0 && config.rasr == (modes[i].bits | 9u));
  }

  region = (region_t){ENERGOS_SRAM_USER_BASE, 40u * 1024u};
  TEST_CHECK(pMpu_Set_Region(&config, &region, MPU_ACC_FULL_RW) == EOS_ERR_OK);
  TEST_CHECK(pMpu_Set_Region(&config, &region, (mpu_access_t)0xffu) ==
             EOS_ERR_INVALID_ARGUMENT);
  // RW, XN, 64 KiB with the top three 8 KiB subregions disabled.
  TEST_CHECK(config.base == ENERGOS_SRAM_USER_BASE);
  TEST_CHECK(config.rasr == 0x1300e01fu);

  const region_t invalid[] = {
      {0, 0}, {0, 16}, {1, 32}, {0x20000000u, 33}, {UINTPTR_MAX - 31u, 64}};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    TEST_CHECK(pMpu_Set_Region(&config, &invalid[i], MPU_ACC_PRIV_RW) ==
               EOS_ERR_INVALID_ARGUMENT);
    TEST_CHECK(config.base == ENERGOS_SRAM_USER_BASE);
    TEST_CHECK(config.rasr == 0x1300e01fu);
  }

  region = (region_t){ENERGOS_USER0_FLASH_BASE, ENERGOS_USER0_FLASH_SIZE};
  TEST_CHECK(pMpu_Set_Region(&config, &region, MPU_ACC_FULL_RO_X) ==
             EOS_ERR_OK);
  TEST_CHECK(config.base == ENERGOS_USER0_FLASH_BASE);
  TEST_CHECK(config.rasr == 0x0600001bu);
}

static void Test_Ramfunc_SVC(test_svc_frame_t *frame) {
  (void)frame;
  task_t loader = {.privilege = T_KERNEL};
  region_t text = {ENERGOS_RAMFUNC_KERNEL_BASE, ENERGOS_RAMFUNC_KERNEL_SIZE};
  region_t data = {ENERGOS_SRAM_BASE, ENERGOS_SRAM_KERNEL_SIZE};
  region_t guard = {text.base - GUARD_REGION_SIZE, GUARD_REGION_SIZE};
  TEST_CHECK(!pMpu_Set_Region(&loader.text, &text, MPU_ACC_PRIV_RO_X));
  TEST_CHECK(!pMpu_Set_Region(&loader.data, &data, MPU_ACC_PRIV_RW));
  TEST_CHECK(!pMpu_Set_Region(&loader.stack_guard, &guard, MPU_ACC_NONE));
  test_current_task = &loader;
  // Thumb: movs r0, #42; bx lr. No Flash controller access in QEMU.
  *(uint32_t *)text.base = 0x4770202Au;
  pMpu_Enable_Region(2, &loader.data);
  pSet_Current_Task_Context();
  TEST_CHECK(Region_Attributes(7) == 0x1000000fu);
  TEST_CHECK(Region_Attributes(4) == 0x1100001fu);
  TEST_CHECK(Region_Attributes(5) == 0x05000015u);
  TEST_CHECK((MPU->RBAR & MPU_RBAR_ADDR_Msk) == ENERGOS_RAMFUNC_KERNEL_BASE);

  // The QEMU harness uses the default map for its own code and MSP.
  MPU->CTRL = MPU_CTRL_PRIVDEFENA_Msk | MPU_CTRL_ENABLE_Msk;
  __DSB();
  __ISB();
  uint32_t (*probe)(void) =
      (uint32_t (*)(void))(ENERGOS_RAMFUNC_KERNEL_BASE | 1u);
  uint32_t result = probe();
  mpu_regions_t builtin = pMpu_Builtin_Regions(T_KERNEL);
  TEST_CHECK(!pMpu_Set_Region(&loader.text, &builtin.text, MPU_ACC_PRIV_RO_X));
  pSet_Current_Task_Context();
  TEST_CHECK(Region_Attributes(4) == 0x1100001fu);
  TEST_CHECK(Region_Attributes(5) == 0x0500001fu);
  TEST_CHECK(Region_Attributes(2) == 0x1100001fu);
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
  Test_Region_Encoding();
  Test_Task_Stack_Frame();
  Test_Slot_Stack_Frame();
  Test_Irq_Save_Restore();
  Test_Task_Privilege_Control();
  TEST_PASS("stm32f411re port tests passed");
}
