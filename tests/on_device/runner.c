#include "test_support.h"
#include "kernel/executable.h"
#include "kernel/fd.h"
#include "kernel/reaper.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "kernel/uart_queue.h"
#include "memory_map.h"
#include "mpu.h"
#include "stm32f411xe.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "portable/uart.h"
#include "user/syscall.h"
#include "util/string.h"
#include "util/crc32.h"

// Expected hardware register values, independent of the port implementation.
enum { TASK_DATA = 4, TASK_TEXT = 5, STACK_GUARD = 7 };
#define KERNEL_RAM_RASR 0x1100001fu
#define KERNEL_TEXT_RASR 0x0500001fu
#define RAMFUNC_RASR 0x05000015u
#define SLOT_WRITE_RASR 0x1100001bu

static const char *suite;
static volatile uint32_t ram_result;
static volatile unsigned erases;
static volatile unsigned programs;
static unsigned simulated_chunks;
static uint32_t payload_crc = UINT32_MAX;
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
  TEST_CHECK(Region(TASK_DATA) == KERNEL_RAM_RASR);
  TEST_CHECK(Region(TASK_TEXT) == RAMFUNC_RASR);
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
    if (i) TEST_CHECK(Task_Stack_Top(slots[i]) != Task_Stack_Top(slots[i - 1]));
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

static semaphore_counter_t permits = SEMAPHORE_COUNTER_INIT(2);
static volatile unsigned passed;

static void Take_Permit(void *param) {
  (void)param;
  TEST_CHECK(Kernel_Semaphore_Counter_Take(&permits) == S_SUCCESS);
  critical_state_t state = Enter_Critical();
  ++passed;
  Exit_Critical(state);
}

static void Test_Permits(void) {
  // A give at the limit must not create a third permit.
  TEST_CHECK(Kernel_Semaphore_Counter_Give(&permits) == S_SUCCESS);
  for (unsigned i = 0; i < 2; ++i)
    TEST_CHECK(Kernel_Semaphore_Counter_Take(&permits) == S_SUCCESS);
  task_t *waiters[2];
  for (unsigned i = 0; i < 2; ++i) {
    tid_t tid = Task_Create("permit", Take_Permit, NULL, T_KERNEL);
    TEST_CHECK(tid);
    waiters[i] = Get_Task(tid);
    TEST_CHECK(waiters[i]);
    Await_State(waiters[i], T_BLOCKED);
  }
  TEST_CHECK(!passed);
  critical_state_t state = Enter_Critical();
  TEST_CHECK(Kernel_Semaphore_Counter_Give(&permits) == S_SUCCESS);
  unsigned first = waiters[0]->state == T_READY ? 0u : 1u;
  TEST_CHECK(waiters[first]->state == T_READY);
  TEST_CHECK(waiters[first ^ 1]->state == T_BLOCKED);
  Exit_Critical(state);
  Await_State(waiters[first], T_UNUSED);
  TEST_CHECK(passed == 1);
  TEST_CHECK(Kernel_Semaphore_Counter_Give(&permits) == S_SUCCESS);
  Await_State(waiters[first ^ 1], T_UNUSED);
  TEST_CHECK(passed == 2);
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
    TEST_CHECK(waiters[i]->wait_node.value == &wake);
  }
  // Exercise reaper queue removal without inducing a hardware fault.
  TEST_CHECK(Task_Fault_Delete(waiters[1]) == waiters[1]->tid);
  Await_State(waiters[1], T_UNUSED);
  TEST_CHECK(!waiters[1]->wait_node.value && !waiters[1]->wait_node.next);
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

#ifdef TEST_EXECUTE_USER0
static volatile tid_t slot_exit_tid;
eos_err_code_t __real_Flash_Erase_From_Ram(user_slot_t slot);
eos_err_code_t __real_Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                             uint8_t *data, size_t size);
void __real_Kernel_Exit(void);

void __wrap_Kernel_Exit(void) {
  task_t *task = Get_Current_Task();
  if ((uintptr_t)task->entry == (ENERGOS_USER0_FLASH_BASE | 1u)) {
    TEST_CHECK(task->privilege == T_USER);
    TEST_CHECK(task->regions.text.base == ENERGOS_USER0_FLASH_BASE);
    TEST_CHECK(task->regions.data.base == ENERGOS_USER0_RAM_BASE);
    suite = "USER0 exit";
    TEST_CHECK(task->stack_guard.base ==
               ENERGOS_USER0_RAM_BASE + GUARD_REGION_SIZE);
    TEST_CHECK(Region(TASK_TEXT) == 0x0600001bu);
    TEST_CHECK(Region(TASK_DATA) == 0x13000019u);
    TEST_CHECK(Region(STACK_GUARD) == 0x1000000fu);
    const volatile uint32_t *report =
        (const volatile uint32_t *)ENERGOS_USER0_RAM_BASE;
    if (report[1]) Device_Fail(report[1]);
    TEST_CHECK(report[2] == task->tid);
    TEST_CHECK(CRC32_Update(UINT32_MAX,
                            (const uint8_t *)ENERGOS_USER0_FLASH_BASE,
                            ENX_LOAD_BUFFER_SIZE + 4) == payload_crc);
    TEST_CHECK(Task_Stack_Top(task) == ENERGOS_USER0_RAM_BASE +
                                           2 * GUARD_REGION_SIZE +
                                           TASK_STACK_SIZE * sizeof(uint32_t));
    slot_exit_tid = task->tid;
  }
  __real_Kernel_Exit();
}
#endif

eos_err_code_t __wrap_Flash_Erase_From_Ram(user_slot_t slot) {
  TEST_CHECK(slot == LOAD_SLOT0 && erases < 3 && !programs);
  TEST_CHECK(__get_PRIMASK() == 1);
  TEST_CHECK(Get_Current_Task()->privilege == T_KERNEL);
  critical_state_t state = Enter_Critical();
  MPU->RNR = TASK_TEXT;
  TEST_CHECK((MPU->RBAR & MPU_RBAR_ADDR_Msk) == ENERGOS_RAMFUNC_KERNEL_BASE);
  TEST_CHECK(MPU->RASR == RAMFUNC_RASR);
  MPU->RNR = TASK_DATA;
  TEST_CHECK((MPU->RBAR & MPU_RBAR_ADDR_Msk) == ENERGOS_USER0_FLASH_BASE);
  TEST_CHECK(MPU->RASR == SLOT_WRITE_RASR);
  Exit_Critical(state);
  // No physical Flash operations on either injected failure.
  ++erases;
  if (erases == 1) return EOS_ERR_IO;
  if (erases == 2) return EOS_ERR_OK;
#ifdef TEST_EXECUTE_USER0
  return __real_Flash_Erase_From_Ram(slot);
#else
  return EOS_ERR_OK;
#endif
}

eos_err_code_t __wrap_Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                             uint8_t *data, size_t size) {
  TEST_CHECK(slot == LOAD_SLOT0 && __get_PRIMASK() == 1);
  TEST_CHECK(data && !((uintptr_t)data & 3u));
  if (erases == 2) {
    TEST_CHECK(simulated_chunks < 2);
    TEST_CHECK(offset == simulated_chunks * ENX_LOAD_BUFFER_SIZE);
    TEST_CHECK(size == (simulated_chunks ? 4u : ENX_LOAD_BUFFER_SIZE));
    ++simulated_chunks;
    return simulated_chunks == 1 ? EOS_ERR_OK : EOS_ERR_TIMEOUT;
  }
  TEST_CHECK(erases == 3 && programs < 2);
  TEST_CHECK(offset == programs * ENX_LOAD_BUFFER_SIZE);
  TEST_CHECK(size == (programs ? 4u : ENX_LOAD_BUFFER_SIZE));
  if (programs)
    TEST_CHECK(data[0] == 0x78 && data[1] == 0x56 && data[2] == 0x34 &&
               data[3] == 0x12);
  payload_crc = CRC32_Update(payload_crc, data, size);
  ++programs;
#ifdef TEST_EXECUTE_USER0
  return __real_Flash_Program_From_Ram(slot, offset, data, size);
#else
  return EOS_ERR_OK;
#endif
}

static void Kernel_Replaced(void *param) {
  TEST_CHECK((__get_CONTROL() & 3u) == 2u);
  TEST_CHECK(Get_Current_Tid() == (uintptr_t)param);
  Execute("user", Device_User, param, T_USER);
  Device_Fail(__LINE__);
}

static void Kernel_Entry(void *param) {
  (void)param;
  tid_t original = Get_Current_Tid();
  Execute(NULL, Kernel_Replaced, NULL, T_KERNEL);
  TEST_CHECK(Get_Current_Tid() == original && (__get_CONTROL() & 3u) == 2u);
  Execute("replaced", Kernel_Replaced, (void *)Get_Current_Tid(), T_KERNEL);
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
  Begin("counting semaphore");
  Test_Permits();
  Begin("ramfunc");
  TEST_CHECK(Task_Create_With_Region(
      "ram", Ram_Task, (void *)41, T_KERNEL,
      &(const region_t){ENERGOS_RAMFUNC_KERNEL_BASE,
                        ENERGOS_RAMFUNC_KERNEL_SIZE},
      &(const region_t){ENERGOS_SRAM_BASE, ENERGOS_SRAM_KERNEL_SIZE}, NULL));
  uint32_t start = pGet_Tick();
  while (!ram_result) {
    TEST_CHECK(pGet_Tick() - start < 3000);
    pPend_Task_Switch();
  }
  TEST_CHECK(ram_result == 42);

  TEST_CHECK(Region(TASK_DATA) == KERNEL_RAM_RASR);
  TEST_CHECK(Region(TASK_TEXT) == KERNEL_TEXT_RASR);
  TEST_CHECK(Region(STACK_GUARD) & MPU_RASR_ENABLE_Msk);
  Begin("execute");
  tid_t tid = Task_Create("exec", Kernel_Entry, 0, T_KERNEL);
  TEST_CHECK(tid);
  start = pGet_Tick();
  for (;;) {
    pPend_Task_Switch();
    critical_state_t state = Enter_Critical();
    mpu_config_t saved = pMpu_Open_User_RAM();
    uint32_t line = device_failure_line;
    uint32_t done = device_complete;
    uint32_t expected_crc = device_payload_crc;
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
      TEST_CHECK(payload_crc == expected_crc);
#ifdef TEST_EXECUTE_USER0
      suite = "execute USER0";
      TEST_CHECK(slot_exit_tid == tid);
#endif
      break;
    }
    TEST_CHECK(pGet_Tick() - start < 15000);
  }
  Begin("load metadata");
  TEST_CHECK(erases == 3 && simulated_chunks == 2 && programs == 2);
  enx_slot_metadata_t metadata;
  TEST_CHECK(ENX_Get_Slot_Metadata(LOAD_SLOT0, &metadata) == EOS_ERR_OK);
  TEST_CHECK(metadata.flags == ENX_SLOT_FL_BUSY);
  TEST_CHECK((uintptr_t)metadata.entry_address ==
             (ENERGOS_USER0_FLASH_BASE | 1u));
  TEST_CHECK(pTask_Entry_Is_Valid(metadata.entry_address));
  TEST_CHECK(!Is_Entry_Address(ENERGOS_USER0_FLASH_BASE, NULL));
  TEST_CHECK(Is_Entry_Address(ENERGOS_USER0_FLASH_BASE | 1u, &metadata));
  const mpu_regions_t *regions = &metadata.regions;
  TEST_CHECK(regions->text.base == ENERGOS_USER0_FLASH_BASE);
  TEST_CHECK(regions->text.size == ENERGOS_USER0_FLASH_SIZE);
  TEST_CHECK(regions->data.base == ENERGOS_USER0_RAM_BASE);
  TEST_CHECK(regions->data.size == ENERGOS_USER0_RAM_SIZE);
  TEST_CHECK(regions->stack.size == TASK_STACK_SIZE * sizeof(uint32_t));
  TEST_CHECK(regions->stack.base == regions->data.base + 2 * GUARD_REGION_SIZE);
  TEST_CHECK(regions->stack.base + regions->stack.size <=
             regions->data.base + regions->data.size);
  TEST_CHECK(!Is_Entry_Address(ENERGOS_USER1_FLASH_BASE | 1u, &metadata));
  TEST_CHECK(!metadata.entry_address && !metadata.flags);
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
  mpu_config_t data;
  const region_t ram = pMpu_Builtin_Regions(T_KERNEL).data;
  TEST_CHECK(!pMpu_Set_Region(&data, &ram, MPU_ACC_PRIV_RW));
  uint32_t *sp = (uint32_t *)pTask_Stack_Init(
      (uintptr_t)(stack + 32), Supervisor, stack, T_KERNEL, &data);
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
