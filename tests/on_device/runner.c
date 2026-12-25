#include "test_support.h"
#include "kernel/fd.h"
#include "kernel/reaper.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "kernel/uart_queue.h"
#include "memory_map.h"
#include "mpu.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "portable/uart.h"
#include "user/syscall.h"
#include "util/string.h"

static const char *suite;
static volatile uint32_t ram_result;
extern const uint32_t *isr_vector[];

static void Log(const char *text) {
  pUART_Send_Emergency(UART_CHANNEL_USER, (const uint8_t *)text, strlen(text));
}

static void Begin(const char *name) {
  suite = name;
  Log("RUN ");
  Log(name);
  Log("\r\n");
}

_Noreturn void Device_Fail(uint32_t line) {
  char digits[11] = {0};
  unsigned i = sizeof(digits) - 1;
  do {
    digits[--i] = '0' + line % 10;
    line /= 10;
  } while (line);
  pDisable_IRQ();
  Log("ENERGOS TESTS FAIL ");
  Log(suite);
  Log(":");
  Log(digits + i);
  Log("\r\n");
  for (;;) __WFI();
}

static RAMFUNC_KERNEL __attribute__((noinline)) uint32_t
Ram_Add(uint32_t value) {
  return value + 1;
}

static uint32_t Region(uint32_t number) {
  critical_state_t state = Enter_Critical();
  MPU->RNR = number;
  uint32_t attributes = MPU->RASR;
  Exit_Critical(state);
  return attributes;
}

static void Ram_Task(void *param) {
  TEST_CHECK(Region(MPU_REGION_TASK_DATA) == MPU_KERNEL_RAM_RASR);
  TEST_CHECK(Region(MPU_REGION_TASK_TEXT) ==
             MPU_RASR_VALUE(pMpu_Size_Field(ENERGOS_RAMFUNC_KERNEL_SIZE),
                            MPU_AP_PRIV_RO, 0u));
  ram_result = Ram_Add((uintptr_t)param);
}

static void Test_Task_Pool(void) {
  // Only the supervisor exists. No temporary task can run before
  // Scheduler_Start.
  task_t *slots[NTASKS - 1];
  TEST_CHECK(!Task_Create(0, Ram_Task, 0, T_KERNEL));
  TEST_CHECK(!Task_Create("bad", 0, 0, T_USER));
  for (unsigned i = 0; i < NTASKS - 1; ++i) {
    tid_t tid = Task_Create("pool", Ram_Task, 0, T_KERNEL);
    TEST_CHECK(tid);
    slots[i] = Get_Task(tid);
    TEST_CHECK(slots[i] && slots[i]->state == T_READY);
    if (i) TEST_CHECK(slots[i]->stack_top != slots[i - 1]->stack_top);
  }
  TEST_CHECK(!Task_Create("full", Ram_Task, 0, T_KERNEL));
  tid_t old = slots[0]->tid;
  Task_Free(slots[0]);
  tid_t next = Task_Create("reuse", Ram_Task, 0, T_KERNEL);
  TEST_CHECK(next && next != old && Get_Task(next) == slots[0]);
  for (unsigned i = 0; i < NTASKS - 1; ++i) Task_Free(slots[i]);
}

static void Test_Descriptors(void) {
  TEST_CHECK(Get_Type_Fd(FD_STDIN) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDERR) == FD_TYPE_UART_DIRECT);
  TEST_CHECK(Close_Fd(FD_STDERR) == EOS_ERR_OK);
  TEST_CHECK(Close_Fd(FD_STDERR) == EOS_ERR_BAD_FD);
  TEST_CHECK(Init_Fd_Table() == EOS_ERR_OK);
  for (int i = 3; i < FD_NUM; ++i)
    TEST_CHECK(Alloc_Fd(FD_TYPE_UART_QUEUE, 0, 0) == i);
  TEST_CHECK(Alloc_Fd(FD_TYPE_UART_DIRECT, 0, 0) == -1);
  TEST_CHECK(Init_Fd_Table() == EOS_ERR_OK);
  for (int i = 3; i < FD_NUM; ++i) TEST_CHECK(Close_Fd(i) == EOS_ERR_OK);
}

static event_t wake;
static volatile unsigned awakened;

static void Waiter(void *param) {
  (void)param;
  TEST_CHECK(Kernel_Event_Wait(&wake, 1, EVENT_FLAG_CLEAR_WAKE) == S_SUCCESS);
  critical_state_t state = Enter_Critical();
  ++awakened;
  Exit_Critical(state);
}

static void Await_State(task_t *task, enum task_state expected) {
  uint32_t start = pGet_Tick();
  for (;;) {
    critical_state_t state = Enter_Critical();
    int ready = task->state == expected;
    Exit_Critical(state);
    if (ready) return;
    TEST_CHECK(pGet_Tick() - start < 3000);
    pPend_Task_Switch();
  }
}

static void Test_Events(void) {
  task_t *waiters[4];
  for (unsigned i = 0; i < 4; ++i) {
    tid_t tid = Task_Create("waiter", Waiter, 0, T_KERNEL);
    TEST_CHECK(tid);
    critical_state_t state = Enter_Critical();
    waiters[i] = Get_Task(tid);
    Exit_Critical(state);
    TEST_CHECK(waiters[i]);
    Await_State(waiters[i], T_BLOCKED);
  }
  // Exercise reaper queue removal without inducing a hardware fault.
  TEST_CHECK(Task_Fault_Delete(waiters[1]) == waiters[1]->tid);
  Await_State(waiters[1], T_UNUSED);
  TEST_CHECK(!waiters[1]->wait_event);
  TEST_CHECK(Kernel_Event_Signal(&wake, 1, EVENT_SIGNAL_FLAG_WAKE_ONE) ==
             S_SUCCESS);
  Await_State(waiters[0], T_UNUSED);
  TEST_CHECK(awakened == 1);
  TEST_CHECK(Kernel_Event_Signal(&wake, 1, EVENT_SIGNAL_FLAG_NONE) ==
             S_SUCCESS);
  Await_State(waiters[2], T_UNUSED);
  Await_State(waiters[3], T_UNUSED);
  TEST_CHECK(awakened == 3);
}

static void Kernel_Replaced(void *param) {
  TEST_CHECK((__get_CONTROL() & 3u) == 2u);
  TEST_CHECK(Get_Current_Tid() == (uintptr_t)param);
  Execute("user", Device_User, param, T_USER, EXECUTE_FLAG_REPLACE);
  Device_Fail(__LINE__);
}

static void Kernel_Entry(void *param) {
  (void)param;
  Execute("replaced", Kernel_Replaced, (void *)Get_Current_Tid(), T_KERNEL,
          EXECUTE_FLAG_REPLACE);
  Device_Fail(__LINE__);
}

static void Supervisor(void *param) {
  (void)param;
  Begin("scheduler");
  TEST_CHECK((__get_CONTROL() & 3u) == 2u);
  TEST_CHECK(Get_Current_Task()->state == T_RUNNING);
  TEST_CHECK(Get_Current_Tid() == Get_Tid());
  spinlock_t lock = SPINLOCK_INIT();
  TEST_CHECK(Spinlock_Lock(&lock) == S_SUCCESS);
  TEST_CHECK(Spinlock_Lock(&lock) == S_REENTER);
  TEST_CHECK(Spinlock_Unlock(&lock) == S_SUCCESS);
  TEST_CHECK(Spinlock_Unlock(&lock) == S_NOT_OWNER);

  Begin("descriptors");
  Test_Descriptors();
  Begin("events and reaper");
  Test_Events();
  Begin("ramfunc");
  TEST_CHECK(
      Task_Create_With_Region("ram", Ram_Task, (void *)41, T_KERNEL,
                              (uint32_t *)ENERGOS_RAMFUNC_KERNEL_BASE,
                              pMpu_Size_Field(ENERGOS_RAMFUNC_KERNEL_SIZE),
                              (uint32_t *)ENERGOS_SRAM_BASE,
                              pMpu_Size_Field(ENERGOS_SRAM_KERNEL_SIZE)));
  uint32_t start = pGet_Tick();
  while (!ram_result) {
    TEST_CHECK(pGet_Tick() - start < 3000);
    pPend_Task_Switch();
  }
  TEST_CHECK(ram_result == 42);

  TEST_CHECK(!Region(MPU_REGION_TASK_DATA));
  TEST_CHECK(!Region(MPU_REGION_TASK_TEXT));
  TEST_CHECK(Region(MPU_REGION_GUARD) & MPU_RASR_ENABLE_Msk);
  Begin("execute");
  tid_t tid = Task_Create("exec", Kernel_Entry, 0, T_KERNEL);
  TEST_CHECK(tid);
  start = pGet_Tick();
  for (;;) {
    pPend_Task_Switch();
    critical_state_t state = Enter_Critical();
    pMpu_Region_State_t saved = pMpu_Open_User_RAM();
    uint32_t line = device_failure_line;
    uint32_t done = device_complete;
    pMpu_Close_User_RAM(saved);
    task_t *task = Get_Task(tid);
    int exited = task && task->state == T_UNUSED;
    Exit_Critical(state);
    if (line) {
      suite = "user_tests.c";
      Device_Fail(line);
    }
    if (exited) {
      TEST_CHECK(done);
      break;
    }
    TEST_CHECK(pGet_Tick() - start < 15000);
  }
  TEST_CHECK(SCB->CFSR == 0);
  Log("ENERGOS TESTS PASS\r\n");
  for (;;) __WFI();
}

void On_Device_Tests(void) {
  Begin("port");
  TEST_CHECK(SCB->VTOR == (uintptr_t)isr_vector);
  TEST_CHECK(MPU->CTRL & MPU_CTRL_ENABLE_Msk);
  critical_state_t outer = Enter_Critical();
  critical_state_t inner = Enter_Critical();
  TEST_CHECK(inner && !outer);
  Exit_Critical(inner);
  TEST_CHECK(__get_PRIMASK());
  Exit_Critical(outer);
  TEST_CHECK(!__get_PRIMASK());
  uint32_t stack[32];
  uint32_t *sp = pTask_Stack_Init(stack + 32, Supervisor, stack, T_KERNEL);
  TEST_CHECK(sp == stack + 15);
  TEST_CHECK(sp[8] == 0xfffffffd && sp[9] == (uintptr_t)stack);
  TEST_CHECK(sp[14] == (uintptr_t)Kernel_Exit &&
             sp[15] == (uintptr_t)Supervisor);
  TEST_CHECK(sp[16] == 0x01000000);
  Begin("slab_tests.c");
  device_slab_tests();
  Begin("ring_buffer_tests.c");
  device_ring_buffer_tests();
  Begin("util_tests.c");
  device_util_tests();
  Begin("fs_tests.c");
  device_fs_tests();
  TEST_CHECK(Init_Fd_Table() == EOS_ERR_OK);
  TEST_CHECK(Task_Create("supervisor", Supervisor, 0, T_KERNEL));
  Begin("task pool");
  Test_Task_Pool();
  Uart_Queue_Init();
  Reaper_Task_Init();
  Scheduler_Start();
  Device_Fail(__LINE__);
}
