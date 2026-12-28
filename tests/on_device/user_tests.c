#include "test_support.h"
#include "kernel/executable.h"
#include "memory_map.h"
#include "util/crc32.h"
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

extern void Device_Check_Registers(const uint32_t *in, uint32_t *out,
                                   volatile uint32_t *handshake);
static volatile uint32_t preemption;

static volatile unsigned rounds[2];
static volatile uintptr_t stack_addresses[2];
static volatile unsigned updates;
static mutex_t update_lock = MUTEX_INIT();

static void Context_Worker(void *param) {
  unsigned id = (uintptr_t)param;
  tid_t tid = Get_Tid();
  uint32_t in[8], out[8];
  stack_addresses[id] = (uintptr_t)in;
  for (unsigned round = 1; round <= 16; ++round) {
    // Limit skew so that both contexts are live for every round.
    rounds[id] = round;
    while (rounds[id ^ 1] < round) Yield();
    for (unsigned i = 0; i < 8; ++i) in[i] = (tid << 16) | (round << 8) | i;
    if (round == 1 && id == 1) {
      while (!preemption) Yield();
      preemption = 2;
    }
    Device_Check_Registers(in, out, round == 1 && !id ? &preemption : NULL);
    for (unsigned i = 0; i < 8; ++i)
      CHECK(out[i] == ((tid << 16) | (round << 8) | i));
    CHECK(Get_Tid() == tid && Control() == 3);
    CHECK((uintptr_t)in == stack_addresses[id]);
    CHECK(Mutex_Lock(&update_lock) == S_SUCCESS);
    unsigned value = updates;
    Yield();
    CHECK(updates == value);
    updates = value + 1;
    CHECK(Mutex_Unlock(&update_lock) == S_SUCCESS);
  }
}

static void Test_Context(void) {
  tid_t other = Create("context", Context_Worker, (void *)1);
  CHECK(other);
  Context_Worker(NULL);
  CHECK(Wait(other) == EOS_ERR_OK);
  CHECK(preemption == 2);
  CHECK(rounds[0] == 16 && rounds[1] == 16 && updates == 32);
  CHECK(stack_addresses[0] != stack_addresses[1]);
}

static volatile unsigned replacement_step;

static void Child_After_Execute(void *param) {
  CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  CHECK(replacement_step == 1);
  Sleep(5);
  replacement_step = 2;
}

static void Child_Before_Execute(void *param) {
  (void)param;
  Sleep(5);
  replacement_step = 1;
  Execute("child-replaced", Child_After_Execute, (void *)Get_Tid(), T_USER);
  CHECK(0);
}

static void Test_Syscalls(void) {
  CHECK((int32_t)pSystem_Call(UINT32_MAX) == EOS_ERR_ERROR);
  CHECK((int32_t)pSystem_Call_Arg1(SYSCALL_SEMAPHORE_TAKE, 0) ==
        S_INVALID_ARGUMENT);
  CHECK((int32_t)pSystem_Call_Arg1(SYSCALL_SEMAPHORE_GIVE,
                                   ENERGOS_USER0_RAM_BASE) ==
        S_INVALID_ARGUMENT);
  CHECK(Write(FD_STDOUT, (const void *)ENERGOS_USER0_FLASH_BASE, 1) ==
        (size_t)EOS_ERR_FAULT);
  CHECK(Read(FD_STDIN, (void *)ENERGOS_USER0_RAM_BASE, 1) ==
        (size_t)EOS_ERR_FAULT);
  CHECK(Write(FD_STDOUT, "x", UINT32_MAX) == (size_t)EOS_ERR_FAULT);
  CHECK(Event_Signal(&event, 0, EVENT_SIGNAL_FLAG_NONE) == S_INVALID_ARGUMENT);
  const uint32_t high = 1u << 31;
  CHECK(Event_Signal(&event, high | 2, EVENT_SIGNAL_FLAG_NONE) == S_SUCCESS);
  CHECK(Event_Wait(&event, high | 1, EVENT_FLAG_CLEAR_WAKE) == S_SUCCESS);
  event_wait_bits_t mask;
  CHECK(Event_Clear_Bits(&event, 2, &mask) == S_SUCCESS && mask == 2);
  CHECK(Event_Clear_Bits(&event, UINT32_MAX, &mask) == S_SUCCESS && !mask);
  tid_t child = Create("child", Child_Before_Execute, NULL);
  CHECK(child && Wait(child) == EOS_ERR_OK);
  CHECK(replacement_step == 2);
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
  CHECK(Wait(child) == EOS_ERR_OK);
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
  CHECK(child && Wait(child) == EOS_ERR_OK);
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

_Alignas(enx_result_t) static const char load_path[] = "/device.enx";

_Static_assert(ENX_LOAD_BUFFER_SIZE == 256 && GUARD_REGION_SIZE == 256 &&
                   TASK_STACK_SIZE * sizeof(uint32_t) == 2048,
               "Update the assembly ENX fixture for the new memory layout");
extern const uint8_t device_slot_image[ENX_LOAD_BUFFER_SIZE + 4];
volatile uint32_t device_payload_crc;

static struct enx_header Valid_Header(void) {
  return (struct enx_header){
      .magic_number = EXECUTABLE_MAGIC_NUMBER,
      .abi_version = 1,
      .text_start = ENERGOS_USER0_FLASH_BASE,
      .text_size = ENX_LOAD_BUFFER_SIZE,
      .data_start = ENERGOS_USER0_RAM_BASE,
      .data_size = 4,
      .bss_size = 12,
      .stack_size = TASK_STACK_SIZE * sizeof(uint32_t),
      .image_size = sizeof(struct enx_header) + sizeof(device_slot_image),
  };
}

// Recompute the CRC even for malformed headers to isolate each validation.
static void Write_Image(struct enx_header header, size_t bytes, int corrupt) {
  uint32_t crc = CRC32_Update(UINT32_MAX, (const uint8_t *)&header,
                              offsetof(struct enx_header, crc32));
  header.crc32 =
      CRC32_Update(crc, device_slot_image, sizeof(device_slot_image)) ^
      UINT32_MAX;
  if (corrupt) header.crc32 ^= 1u;
  int fd = Open(load_path, FS_O_CREAT | FS_O_TRUNC | FS_O_WRITE);
  CHECK(fd > FD_STDERR);
  CHECK(bytes <= sizeof(header) + sizeof(device_slot_image));
  size_t n = bytes < sizeof(header) ? bytes : sizeof(header);
  CHECK(Write(fd, &header, n) == n);
  if (bytes > n) CHECK(Write(fd, device_slot_image, bytes - n) == bytes - n);
  CHECK(Close(fd) == EOS_ERR_OK);
}

static int Load_Failed(const char *path, user_slot_t slot,
                       eos_err_code_t expected) {
  task_entry_t entry = Device_User;
  tid_t tid = Get_Tid();
  eos_err_code_t actual = Load_Task(path, slot, &entry);
  CHECK(entry == Device_User);
  CHECK(Get_Tid() == tid && Control() == 3);
  return actual == expected;
}

#define Expect_Load_Error(path, slot, expected) \
  CHECK(Load_Failed(path, slot, expected))

static void Test_Bad_Images(void) {
  struct enx_header valid = Valid_Header();
  Write_Image(valid, sizeof(valid) - 1, 0);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_BAD_HANDLE);
  Write_Image(valid, valid.image_size - 4, 0);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_INVALID_ARGUMENT);
  Write_Image(valid, valid.image_size, 1);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_INVALID_ARGUMENT);

  // Keep each assertion on its own source line for the UART failure report.
  struct enx_header h = valid;
#define REJECT_IMAGE(field, value, error)            \
  do {                                               \
    h = valid;                                       \
    h.field = (value);                               \
    Write_Image(h, valid.image_size, 0);             \
    Expect_Load_Error(load_path, LOAD_SLOT0, error); \
  } while (0)
  REJECT_IMAGE(magic_number, 0, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(flags, ENX_FL_KERNEL, EOS_ERR_NOT_PERMITTED);
  REJECT_IMAGE(flags, 0x8000u, EOS_ERR_BAD_HANDLE);
  REJECT_IMAGE(text_start, valid.text_start + 4, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(data_start, ENERGOS_USER1_RAM_BASE, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(text_size, 0, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(text_size, UINT32_MAX, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(data_size, UINT32_MAX, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(bss_size, UINT32_MAX, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(stack_size, ENERGOS_LOADABLE_MIN_STACK_SIZE - GUARD_REGION_SIZE,
               EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(stack_size, valid.stack_size - 1, EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(stack_size, ENERGOS_USER0_RAM_SIZE - GUARD_REGION_SIZE,
               EOS_ERR_INVALID_ARGUMENT);
  REJECT_IMAGE(image_size, UINT32_MAX, EOS_ERR_INVALID_ARGUMENT);
#undef REJECT_IMAGE
  h = valid;
  h.text_size--;
  h.data_size++;
  Write_Image(h, valid.image_size, 0);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_INVALID_ARGUMENT);
}

static void Reject_Entry(task_entry_t entry, enum task_privilege privilege) {
  tid_t tid = Get_Tid();
  Execute("rejected", entry, (void *)tid, privilege);
  CHECK(Get_Tid() == tid && Control() == 3);
}

static void Test_Load_Task(void) {
  CHECK(Write(FD_STDOUT, "RUN load args\r\n", 15) == 15);
  Expect_Load_Error(NULL, LOAD_SLOT0, EOS_ERR_INVALID_ARGUMENT);
  CHECK(Load_Task(load_path, LOAD_SLOT0, NULL) == EOS_ERR_INVALID_ARGUMENT);
  Expect_Load_Error((const char *)UINTPTR_MAX, LOAD_SLOT0,
                    EOS_ERR_NOT_PERMITTED);
  char path[SYSCALL_MAX_STRING_SIZE];
  for (size_t i = 0; i < sizeof(path); ++i) path[i] = 'a';
  Expect_Load_Error(path, LOAD_SLOT0, EOS_ERR_INVALID_ARGUMENT);
  CHECK((int32_t)pSystem_Call_Arg3(SYSCALL_LOAD_TASK, (uintptr_t)load_path,
                                   LOAD_SLOT0, (uintptr_t)load_path) ==
        EOS_ERR_NOT_PERMITTED);

  _Alignas(enx_result_t) uint8_t raw[sizeof(enx_result_t) + 1];
  CHECK((int32_t)pSystem_Call_Arg3(SYSCALL_LOAD_TASK, (uintptr_t)load_path,
                                   LOAD_SLOT0, (uintptr_t)&raw[1]) ==
        EOS_ERR_INVALID_ARGUMENT);
  CHECK((int32_t)pSystem_Call_Arg3(SYSCALL_LOAD_TASK, (uintptr_t)load_path,
                                   LOAD_SLOT0, ENERGOS_USER0_RAM_BASE - 4u) ==
        EOS_ERR_NOT_PERMITTED);
  CHECK(Write(FD_STDOUT, "RUN load errors\r\n", 17) == 17);
  Expect_Load_Error(load_path, LOAD_SLOT_COUNT, EOS_ERR_INVALID_ARGUMENT);
  Expect_Load_Error(load_path, LOAD_SLOT3, EOS_ERR_INVALID_ARGUMENT);
  Reject_Entry((task_entry_t)(ENERGOS_USER0_FLASH_BASE | 1u), T_USER);
  // More requests than the two-entry pool, all before creating the file.
  for (unsigned i = 0; i < 3; ++i)
    Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_NO_ENTRY);
  Test_Bad_Images();

  CHECK(Write(FD_STDOUT, "RUN load image\r\n", 16) == 16);
  struct enx_header header = Valid_Header();
  Write_Image(header, header.image_size, 0);
  device_payload_crc =
      CRC32_Update(UINT32_MAX, device_slot_image, sizeof(device_slot_image));
  Expect_Load_Error(load_path, LOAD_SLOT1, EOS_ERR_INVALID_ARGUMENT);
  // The Flash wrappers fail one erase and one program before allowing success.
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_IO);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_TIMEOUT);
  task_entry_t entry = NULL;
  tid_t tid = Get_Tid();
  CHECK(Load_Task(load_path, LOAD_SLOT0, &entry) == EOS_ERR_OK);
  CHECK((uintptr_t)entry == (ENERGOS_USER0_FLASH_BASE | 1u));
  CHECK(Get_Tid() == tid && Control() == 3);
  Reject_Entry((task_entry_t)ENERGOS_USER0_FLASH_BASE, T_USER);
  Reject_Entry((task_entry_t)(ENERGOS_USER0_FLASH_BASE + 3u), T_USER);
  Reject_Entry((task_entry_t)(ENERGOS_USER1_FLASH_BASE | 1u), T_USER);
  Reject_Entry(entry, T_KERNEL);
  Expect_Load_Error(load_path, LOAD_SLOT0, EOS_ERR_BUSY);
  device_complete = 1;
#ifdef TEST_EXECUTE_USER0
  CHECK(Write(FD_STDOUT, "RUN execute USER0\r\n", 19) == 19);
  Execute("device.enx", entry, (void *)tid, T_USER);
  CHECK(0);
#endif
}

// Inspect the incoming registers before a C prologue can use them.
__attribute__((used)) static void Check_Replacement(void *param,
                                                    uint32_t dirty) {
  CHECK(!dirty);
  CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  CHECK(Wait(UINT32_MAX) == EOS_ERR_NO_ENTRY);
  CHECK(Wait(0) == EOS_ERR_INVALID_ARGUMENT);
  CHECK(Wait(Get_Tid()) == EOS_ERR_INVALID_ARGUMENT);
  CHECK(Wakeup(0) == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  uint32_t before = Get_Tick();
  Sleep(5);
  CHECK(Get_Tick() - before >= 5);
  Print_Task_List();
  CHECK(Write(FD_STDOUT, "RUN sync\r\n", 10) == 10);
  Test_Sync();
  CHECK(Write(FD_STDOUT, "RUN context\r\n", 13) == 13);
  Test_Context();
  CHECK(Write(FD_STDOUT, "RUN syscalls\r\n", 14) == 14);
  Test_Syscalls();
  Test_Fd();
  Test_Load_Task();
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
  // Bypass the enum conversion in the wrapper and exercise r12 through SVC.
  const uint32_t invalid[] = {2u, 0x100u, 0x101u, 0x80000100u};
  for (unsigned i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    CHECK(pSystem_Call_Arg4(SYSCALL_EXECUTE, (uintptr_t)"invalid",
                            (uintptr_t)Forbidden, 0,
                            invalid[i]) == SYSCALL_EXECUTE);
    CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  }
  Execute("denied", Forbidden, 0, T_KERNEL);
  Execute("invalid", Forbidden, 0, (enum task_privilege)2);
  Execute("thumb", (task_entry_t)((uintptr_t)Forbidden & ~1u), 0, T_USER);
  Execute(NULL, Forbidden, 0, T_USER);
  Execute((const char *)UINTPTR_MAX, Forbidden, 0, T_USER);
  char name[TASK_NAME_MAX_SIZE];
  for (size_t i = 0; i < sizeof(name); ++i) name[i] = 'x';
  Execute(name, Forbidden, 0, T_USER);
  CHECK(Get_Tid() == (uintptr_t)param && Control() == 3);
  Execute("new-user", Replaced, param, T_USER);
  CHECK(0);
}
