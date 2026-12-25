#include <stdint.h>

#include "kernel/syscall_defs.h"
#include "user/resource_manager.h"
#include "test_support.h"
#include "user/sync.h"
#include "user/syscall.h"

static uint32_t captured_syscall;
static uint32_t captured_args[4];
static uint32_t result;
static uint32_t wait_results[3];
static uint32_t wait_result_count;
static uint32_t wait_result_index;
static uint8_t captured_write_byte;
static uint8_t next_read_byte;

uint32_t pSystem_Call(uint32_t sysnum) {
  captured_syscall = sysnum;
  return result;
}

uint32_t pSystem_Call_Arg1(uint32_t sysnum, uint32_t arg0) {
  captured_syscall = sysnum;
  captured_args[0] = arg0;
  if (sysnum == SYSCALL_WAIT && wait_result_index < wait_result_count)
    return wait_results[wait_result_index++];
  return result;
}

uint32_t pSystem_Call_Arg2(uint32_t sysnum, uint32_t arg0, uint32_t arg1) {
  captured_syscall = sysnum;
  captured_args[0] = arg0;
  captured_args[1] = arg1;
  return result;
}

uint32_t pSystem_Call_Arg3(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2) {
  captured_syscall = sysnum;
  captured_args[0] = arg0;
  captured_args[1] = arg1;
  captured_args[2] = arg2;
  if (sysnum == SYSCALL_WRITE && arg1 != 0 && arg2 == 1u)
    captured_write_byte = *(const uint8_t *)(uintptr_t)arg1;
  if (sysnum == SYSCALL_READ && arg1 != 0 && arg2 == 1u)
    *(uint8_t *)(uintptr_t)arg1 = next_read_byte;
  return result;
}

uint32_t pSystem_Call_Arg4(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                           uint32_t arg2, uint32_t arg3) {
  captured_syscall = sysnum;
  captured_args[0] = arg0;
  captured_args[1] = arg1;
  captured_args[2] = arg2;
  captured_args[3] = arg3;
  return result;
}

static void Test_Simple_Calls(void) {
  Yield();
  TEST_CHECK(captured_syscall == SYSCALL_YIELD);
  Exit();
  TEST_CHECK(captured_syscall == SYSCALL_EXIT);
  Print_Task_List();
  TEST_CHECK(captured_syscall == SYSCALL_PRINT_TASKS);

  result = 0x1234u;
  TEST_CHECK(Get_Tick() == result && captured_syscall == SYSCALL_GET_TICK);
  TEST_CHECK(Get_Tid() == result && captured_syscall == SYSCALL_GET_TID);

  Sleep(27);
  TEST_CHECK(captured_syscall == SYSCALL_SLEEP && captured_args[0] == 27);
  TEST_CHECK(Wakeup(81) == result && captured_syscall == SYSCALL_WAKEUP);
  TEST_CHECK(captured_args[0] == 81);
  TEST_CHECK(Close(7) == (eos_err_code_t)(int32_t)result &&
             captured_syscall == SYSCALL_CLOSE);
  TEST_CHECK(captured_args[0] == 7);
}

static void Test_Argument_Calls(void) {
  char name[] = "worker";
  char path[] = "/data";
  uint8_t buffer[8];
  int parameter = 42;
  void (*entry)(void *) = (void (*)(void *))0x1234u;

  result = 19;
  TEST_CHECK(Create(name, entry, &parameter) == result);
  TEST_CHECK(captured_syscall == SYSCALL_CREATE);
  TEST_CHECK(captured_args[0] == (uint32_t)name);
  TEST_CHECK(captured_args[1] == (uint32_t)entry);
  TEST_CHECK(captured_args[2] == (uint32_t)&parameter);

  Execute(name, entry, &parameter, T_USER, EXECUTE_FLAG_NONE);
  TEST_CHECK(captured_syscall == SYSCALL_EXECUTE && SYSCALL_EXECUTE == 27);
  TEST_CHECK(captured_args[0] == (uint32_t)name);
  TEST_CHECK(captured_args[1] == (uint32_t)entry);
  TEST_CHECK(captured_args[2] == (uint32_t)&parameter);
  TEST_CHECK(captured_args[3] == EXECUTE_FLAG_NONE);

  TEST_CHECK(SYSCALL_EXECUTE_FILE == 26);
  TEST_CHECK(Execute_File(path, LOAD_SLOT2, EXECUTE_FLAG_NONE) ==
             (int32_t)result);
  TEST_CHECK(captured_syscall == SYSCALL_EXECUTE_FILE);
  TEST_CHECK(captured_args[0] == (uint32_t)path);
  TEST_CHECK(captured_args[1] == LOAD_SLOT2);
  TEST_CHECK(captured_args[2] == EXECUTE_FLAG_NONE);

  result = (uint32_t)EOS_ERR_BUSY;
  Execute(name, entry, &parameter, T_KERNEL, EXECUTE_FLAG_REPLACE);
  TEST_CHECK(captured_syscall == SYSCALL_EXECUTE);
  TEST_CHECK(captured_args[3] == 0x101u);

  captured_syscall = UINT32_MAX;
  Execute(name, entry, &parameter, (enum task_privilege)2, EXECUTE_FLAG_NONE);
  TEST_CHECK(captured_syscall == UINT32_MAX);
  Execute(name, entry, &parameter, T_USER, (enum execute_flag_bits_t)2u);
  TEST_CHECK(captured_syscall == UINT32_MAX);

  TEST_CHECK(Execute_File(path, LOAD_SLOT0, EXECUTE_FLAG_REPLACE) ==
             EOS_ERR_BUSY);
  TEST_CHECK(captured_syscall == SYSCALL_EXECUTE_FILE);
  TEST_CHECK(captured_args[0] == (uint32_t)path);
  TEST_CHECK(captured_args[1] == LOAD_SLOT0);
  TEST_CHECK(captured_args[2] == EXECUTE_FLAG_REPLACE);
  result = 19;

  TEST_CHECK(Read(3, buffer, sizeof(buffer)) == result);
  TEST_CHECK(captured_syscall == SYSCALL_READ);
  TEST_CHECK(captured_args[0] == 3 && captured_args[1] == (uint32_t)buffer);
  TEST_CHECK(captured_args[2] == sizeof(buffer));

  TEST_CHECK(Write(4, buffer, 5) == result);
  TEST_CHECK(captured_syscall == SYSCALL_WRITE);
  TEST_CHECK(captured_args[0] == 4 && captured_args[1] == (uint32_t)buffer);
  TEST_CHECK(captured_args[2] == 5);

  TEST_CHECK(Open(path, FS_O_RDWR | FS_O_CREAT) == (int32_t)result);
  TEST_CHECK(captured_syscall == SYSCALL_OPEN);
  TEST_CHECK(captured_args[0] == (uint32_t)path);
  TEST_CHECK(captured_args[1] == (FS_O_RDWR | FS_O_CREAT));

  TEST_CHECK(Seek(9, -3, FS_SEEK_END) == (off_t)result);
  TEST_CHECK(captured_syscall == SYSCALL_SEEK);
  TEST_CHECK(captured_args[0] == 9 && captured_args[1] == (uint32_t)-3);
  TEST_CHECK(captured_args[2] == FS_SEEK_END);
}

static void Test_Wait_Results(void) {
  wait_results[0] = WAIT_RESULT_PENDING;
  wait_results[1] = WAIT_RESULT_PENDING;
  wait_results[2] = WAIT_RESULT_COMPLETE;
  wait_result_count = 3;
  wait_result_index = 0;
  TEST_CHECK(Wait(0x55u) == 0x55u);
  TEST_CHECK(captured_syscall == SYSCALL_WAIT);
  TEST_CHECK(captured_args[0] == 0x55u && wait_result_index == 3);

  wait_results[0] = WAIT_RESULT_INVALID;
  wait_result_count = 1;
  wait_result_index = 0;
  TEST_CHECK(Wait(0) == 0);
  TEST_CHECK(wait_result_index == 1);
}

static void Test_Event_Calls(void) {
  event_t event = {0};
  event_wait_bits_t previous_mask = 0;
  const event_wait_bits_t mask = 0x5u;
  const event_flag_bits_t wait_flags = EVENT_FLAG_WAIT_ALL;
  const event_signal_flag_bits_t signal_flags = EVENT_SIGNAL_FLAG_WAKE_ONE;

  result = S_SUCCESS;
  TEST_CHECK(Event_Wait(&event, mask, wait_flags) == S_SUCCESS);
  TEST_CHECK(captured_syscall == SYSCALL_EVENT_WAIT);
  TEST_CHECK(captured_args[0] == (uint32_t)(uintptr_t)&event);
  TEST_CHECK(captured_args[1] == mask && captured_args[2] == wait_flags);

  TEST_CHECK(Event_Signal(&event, mask, signal_flags) == S_SUCCESS);
  TEST_CHECK(captured_syscall == SYSCALL_EVENT_SIGNAL);
  TEST_CHECK(captured_args[0] == (uint32_t)(uintptr_t)&event);
  TEST_CHECK(captured_args[1] == mask && captured_args[2] == signal_flags);

  TEST_CHECK(Event_Clear_Bits(&event, mask, &previous_mask) == S_SUCCESS);
  TEST_CHECK(captured_syscall == SYSCALL_EVENT_CLEAR_BITS);
  TEST_CHECK(captured_args[0] == (uint32_t)(uintptr_t)&event);
  TEST_CHECK(captured_args[1] == mask);
  TEST_CHECK(captured_args[2] == (uint32_t)(uintptr_t)&previous_mask);
}

static void Test_Resource_Manager_Calls(void) {
  result = 7;
  TEST_CHECK(RM_Acquire(RM_GPIO_LED0, RM_ACCESS_READ | RM_ACCESS_WRITE) == 7);
  TEST_CHECK(captured_syscall == SYSCALL_RM_ACQUIRE);
  TEST_CHECK(captured_args[0] == RM_GPIO_LED0 &&
             captured_args[1] == (RM_ACCESS_READ | RM_ACCESS_WRITE));

  result = (uint32_t)(int32_t)EOS_ERR_OK;
  TEST_CHECK(RM_Release(7) == EOS_ERR_OK);
  TEST_CHECK(captured_syscall == SYSCALL_RM_RELEASE);
  TEST_CHECK(captured_args[0] == 7);

  TEST_CHECK(RM_GPIO_Configure(7, RM_GPIO_OUTPUT_PUSH_PULL, RM_GPIO_PULL_UP,
                               RM_GPIO_SPEED_HIGH) == EOS_ERR_OK);
  TEST_CHECK(captured_syscall == SYSCALL_RM_GPIO_CONFIGURE);
  TEST_CHECK(captured_args[0] == 7);
  TEST_CHECK(captured_args[1] == RM_GPIO_OUTPUT_PUSH_PULL);
  TEST_CHECK(captured_args[2] == RM_GPIO_PULL_UP);
  TEST_CHECK(captured_args[3] == RM_GPIO_SPEED_HIGH);

  result = 1;
  TEST_CHECK(RM_GPIO_Write(7, 1) == EOS_ERR_OK);
  TEST_CHECK(captured_syscall == SYSCALL_WRITE);
  TEST_CHECK(captured_args[0] == 7 && captured_args[2] == 1);
  TEST_CHECK(captured_write_byte == 1);

  next_read_byte = 1;
  TEST_CHECK(RM_GPIO_Read(7) == 1);
  TEST_CHECK(captured_syscall == SYSCALL_READ);
  TEST_CHECK(captured_args[0] == 7 && captured_args[2] == 1);

  next_read_byte = 0;
  TEST_CHECK(RM_GPIO_Read(7) == 0);

  TEST_CHECK(RM_GPIO_Write(7, 2) == EOS_ERR_INVALID_ARGUMENT);

  result = (uint32_t)(int32_t)EOS_ERR_BAD_HANDLE;
  TEST_CHECK(RM_GPIO_Write(7, 1) == EOS_ERR_BAD_HANDLE);
  TEST_CHECK(RM_GPIO_Read(7) == EOS_ERR_BAD_HANDLE);
}

int main(void) {
  Test_Simple_Calls();
  Test_Argument_Calls();
  Test_Wait_Results();
  Test_Event_Calls();
  Test_Resource_Manager_Calls();
  TEST_PASS("user syscall tests passed");
}
