#include "test_support.h"
#include "portable/kernel_config.h"
#include "user/resource_manager.h"
#include "user/sync.h"
#include "user/syscall.h"
#include "user/syscall_defs.h"
#include "user/syscall_internal.h"

volatile uint32_t device_failure_line;
volatile uint32_t device_complete;
static volatile uint32_t phase;
static mutex_t mutex = MUTEX_INIT();
static semaphore_binary_t gate = SEMAPHORE_BINARY_INIT();
static event_t event;

#define CHECK(expr)                   \
  do {                                \
    if (!(expr)) {                    \
      device_failure_line = __LINE__; \
      Exit();                         \
      for (;;) {                      \
      }                               \
    }                                 \
  } while (0)

static uint32_t Control(void) {
  uint32_t result;
  __asm volatile("mrs %0, control" : "=r"(result));
  return result & 3u;
}

static void Worker(void *param) {
  CHECK(Get_Tid() != (uintptr_t)param);
  CHECK(Mutex_Try_Lock(&mutex) == S_BUSY);
  CHECK(Mutex_Unlock(&mutex) == S_NOT_OWNER);
  phase = 1;
  CHECK(Mutex_Lock(&mutex) == S_SUCCESS);
  CHECK(Mutex_Unlock(&mutex) == S_SUCCESS);
  phase = 2;
  CHECK(Semaphore_Binary_Take(&gate) == S_SUCCESS);
  CHECK(Event_Signal(&event, 2, EVENT_SIGNAL_FLAG_WAKE_ONE) == S_SUCCESS);
  phase = 3;
  Sleep(5000);
  phase = 4;
  CHECK(Mutex_Lock(&mutex) == S_SUCCESS);
  // Exit with a held mutex to exercise dead-owner recovery.
}

static void Test_Sync(void) {
  // Pass the raw address through SVC without forming a misaligned C pointer.
  _Alignas(mutex_t) uint8_t bytes[sizeof(mutex_t) + 1] = {0};
  uint32_t address = (uintptr_t)&bytes[1];
  CHECK(pSystem_Call_Arg1(SYSCALL_MUTEX_LOCK, address) ==
        (uint32_t)S_INVALID_ARGUMENT);
  CHECK(pSystem_Call_Arg1(SYSCALL_MUTEX_TRY_LOCK, address) ==
        (uint32_t)S_INVALID_ARGUMENT);
  CHECK(pSystem_Call_Arg1(SYSCALL_MUTEX_UNLOCK, address) ==
        (uint32_t)S_INVALID_ARGUMENT);
  CHECK(Mutex_Lock(0) == S_INVALID_ARGUMENT);
  CHECK(Mutex_Lock(&mutex) == S_SUCCESS);
  CHECK(Mutex_Try_Lock(&mutex) == S_REENTER);
  CHECK(Semaphore_Binary_Take(&gate) == S_SUCCESS);
  tid_t child = Create("worker", Worker, (void *)Get_Tid());
  CHECK(child);
  // No yield here. Only timer preemption can start the worker.
  while (!phase) {
  }
  CHECK(phase == 1);
  CHECK(Mutex_Unlock(&mutex) == S_SUCCESS);
  while (phase == 1) Yield();
  CHECK(phase == 2);
  CHECK(Event_Signal(&event, 1, EVENT_SIGNAL_FLAG_NONE) == S_SUCCESS);
  CHECK(Semaphore_Binary_Give(&gate) == S_SUCCESS);
  CHECK(Event_Wait(&event, 3, EVENT_FLAG_WAIT_ALL | EVENT_FLAG_CLEAR_WAKE) ==
        S_SUCCESS);
  uint32_t mask = UINT32_MAX;
  CHECK(Event_Clear_Bits(&event, 3, &mask) == S_SUCCESS && !mask);
  CHECK(Event_Wait(&event, 0, EVENT_FLAG_NONE) == S_INVALID_ARGUMENT);
  CHECK(Event_Clear_Bits(&event, 1, (uint32_t *)&event) == S_INVALID_ARGUMENT);
  while (phase == 2) Yield();
  uint32_t start = Get_Tick();
  while (phase == 3) {
    CHECK(Wakeup(child) == child);
    Yield();
  }
  CHECK(Get_Tick() - start < 3000);
  CHECK(Wait(child) == child);
  CHECK(Mutex_Lock(&mutex) == S_DEADTASK);
  CHECK(Mutex_Unlock(&mutex) == S_SUCCESS);
  semaphore_counter_t counter = SEMAPHORE_COUNTER_INIT(2);
  CHECK(Semaphore_Counter_Take(&counter) == S_SUCCESS);
  CHECK(Semaphore_Counter_Take(&counter) == S_SUCCESS);
  CHECK(Semaphore_Counter_Give(&counter) == S_SUCCESS);
  CHECK(Semaphore_Counter_Give(&counter) == S_SUCCESS);
}

static void Foreign_Fd(void *param) {
  CHECK(Close((int)param) == EOS_ERR_BAD_FD);
  CHECK(RM_Acquire(RM_GPIO_LED0, RM_ACCESS_WRITE) > 0);
  Exit();
}

static void Test_Fd(void) {
  char data[3] = {0};
  CHECK(Close(-1) == EOS_ERR_BAD_FD);
  char long_path[SYSCALL_MAX_STRING_SIZE];
  for (unsigned i = 0; i < sizeof(long_path); ++i) long_path[i] = 'a';
  CHECK(Open(long_path, FS_O_READ) == EOS_ERR_INVALID_ARGUMENT);
  CHECK(Open((const char *)UINTPTR_MAX, FS_O_READ) == EOS_ERR_FAULT);
  CHECK(Open(0, FS_O_READ) == EOS_ERR_INVALID_ARGUMENT);
  CHECK(Read(FD_STDIN, (void *)"ro", 1) == (size_t)EOS_ERR_FAULT);
  CHECK(Write(FD_STDOUT, (void *)UINTPTR_MAX, 2) == (size_t)EOS_ERR_FAULT);
  CHECK(Write(FD_STDOUT, "RUN fd\r\n", 8) == 8);
  int fd = Open("/device", FS_O_CREAT | FS_O_RDWR | FS_O_TRUNC);
  CHECK(fd > FD_STDERR);
  CHECK(Write(fd, "abc", 3) == 3);
  CHECK(Seek(fd, -2, FS_SEEK_END) == 1);
  CHECK(Read(fd, data, sizeof(data)) == 2);
  CHECK(data[0] == 'b' && data[1] == 'c');
  tid_t child = Create("foreign", Foreign_Fd, (void *)fd);
  CHECK(child && Wait(child) == child);
  CHECK(Close(fd) == EOS_ERR_OK);
  CHECK(Close(fd) == EOS_ERR_BAD_FD);
  CHECK(RM_Acquire(RM_GPIO_RESOURCE_INVALID, RM_ACCESS_READ) ==
        EOS_ERR_NO_ENTRY);
  rm_handle_t led = RM_Acquire(RM_GPIO_LED0, RM_ACCESS_READ_WRITE);
  CHECK(led > 0);
  CHECK(RM_Acquire(RM_GPIO_LED0, RM_ACCESS_WRITE) == EOS_ERR_BUSY);
  CHECK(RM_GPIO_Configure(led, RM_GPIO_OUTPUT_PUSH_PULL, RM_GPIO_PULL_NONE,
                          RM_GPIO_SPEED_LOW) == EOS_ERR_OK);
  CHECK(RM_GPIO_Write(led, 1) == EOS_ERR_OK);
  CHECK(RM_GPIO_Read(led) == 1);
  CHECK(RM_GPIO_Write(led, 0) == EOS_ERR_OK);
  CHECK(RM_Release(led) == EOS_ERR_OK);
}

// Inspect the incoming registers before a C prologue can use them.
__attribute__((used)) static void Check_Replacement(void *param,
                                                    uint32_t dirty) {
  CHECK(!dirty);
  CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  CHECK(Wait(UINT32_MAX) == 0);
  CHECK(Wakeup(0) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  uint32_t before = Get_Tick();
  Sleep(5);
  CHECK(Get_Tick() - before >= 5);
  Print_Task_List();
  CHECK(Write(FD_STDOUT, "RUN sync\r\n", 10) == 10);
  Test_Sync();
  Test_Fd();
  device_complete = 1;
}

__attribute__((naked)) static void Replaced(void *param
                                            __attribute__((unused))) {
  __asm volatile(
      "orr r1, r2\n"
      "orr r1, r3\n"
      "orr r1, r4\n"
      "orr r1, r5\n"
      "orr r1, r6\n"
      "orr r1, r7\n"
      "orr r1, r8\n"
      "orr r1, r9\n"
      "orr r1, r10\n"
      "orr r1, r11\n"
      "orr r1, r12\n"
      "b Check_Replacement");
}

static void Forbidden(void *param) {
  (void)param;
  CHECK(0);
}

void Device_User(void *param) {
  CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  Execute("denied", Forbidden, 0, T_KERNEL, EXECUTE_FLAG_REPLACE);
  Execute("flags", Forbidden, 0, T_USER, EXECUTE_FLAG_NONE);
  Execute("invalid", Forbidden, 0, T_USER, (enum execute_flag_bits_t)2);
  Execute("thumb", 0, 0, T_USER, EXECUTE_FLAG_REPLACE);
  CHECK(Execute_File("test.enx", LOAD_SLOT0, EXECUTE_FLAG_REPLACE) ==
        EOS_ERR_ERROR);
  Execute("new-user", Replaced, param, T_USER, EXECUTE_FLAG_REPLACE);
  CHECK(0);
}
