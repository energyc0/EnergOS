#include <stdint.h>

#include "fs.h"
#include "kernel/executable.h"
#include "kernel/fd.h"
#include "kernel/resource_manager.h"
#include "kernel/syscall_defs.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "user/resource_manager.h"
#include "test_support.h"

#define USER_RAM_SIZE 128u

_Alignas(USER_RAM_SIZE) uint8_t test_user_ram[USER_RAM_SIZE];
__asm__(
    ".global __user_ram_start\n"
    ".set __user_ram_start, test_user_ram\n"
    ".global __user_ram_end\n"
    ".set __user_ram_end, test_user_ram + 128\n"
    ".global __user_text_start\n"
    ".set __user_text_start, test_user_ram + 128\n"
    ".global __user_text_end\n"
    ".set __user_text_end, test_user_ram + 128\n");

struct fs_file {
  uint32_t marker;
};

static task_t current_task;
static struct fs_file test_file;
static uint32_t open_fd_calls;
static uint32_t read_fd_calls;
static uint32_t write_fd_calls;
static uint32_t mutex_lock_calls;
static uint32_t mutex_unlock_calls;
static uint32_t mutex_try_lock_calls;
static uint32_t semaphore_take_calls;
static uint32_t semaphore_give_calls;
static uint32_t task_sleep_calls;
static uint32_t captured_sleep_ticks;
static semaphore_counter_t *captured_semaphore;
static uint32_t event_wait_calls;
static uint32_t event_signal_calls;
static uint32_t event_clear_calls;
static event_t *captured_event;
static event_wait_bits_t captured_event_mask;
static event_flag_bits_t captured_event_wait_flags;
static event_signal_flag_bits_t captured_event_signal_flags;
static char opened_path[SYSCALL_MAX_STRING_SIZE];
static fs_open_flags opened_flags;
static int captured_fd;
static void *captured_buffer;
static const void *captured_const_buffer;
static size_t captured_length;
static rm_resource_id_t captured_rm_id;
static uint32_t captured_rm_access;
static rm_handle_t captured_rm_handle;
static rm_gpio_mode_t captured_rm_mode;
static rm_gpio_pull_t captured_rm_pull;
static rm_gpio_speed_t captured_rm_speed;
static uint32_t rm_acquire_calls;
static uint32_t rm_release_calls;
static uint32_t rm_configure_calls;

mutex_t tasks_mutex = MUTEX_INIT();

task_t *Get_Current_Task(void) { return &current_task; }
tid_t Get_Current_Tid(void) { return current_task.tid; }
task_t *Get_Task(tid_t tid) {
  (void)tid;
  return 0;
}

tid_t Task_Create(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege) {
  (void)name;
  (void)entry;
  (void)param;
  (void)privilege;
  return EOS_ERR_OK;
}

void Task_Free(task_t *task) { (void)task; }
eos_err_code_t Task_Wait(tid_t tid) {
  TEST_CHECK(tid == 42);
  return EOS_ERR_BUSY;
}
void Kernel_Exit(void) {}
void Kernel_Task_Sleep(uint32_t ticks) {
  captured_sleep_ticks = ticks;
  task_sleep_calls++;
}
void Kernel_Print_Tasks(void) {}
void pPend_Task_Switch(void) {}
void pSet_Current_Task_Context(void) {}
void pJump_Task(void) {}

static unsigned entry_checks;
static uintptr_t checked_entry;
static unsigned replacements;
static enum task_privilege expected_privilege;
static const char kernel_name[] = "k";

void Task_Replace(const char *name, task_entry_t entry, void *param,
                  enum task_privilege privilege) {
  ++replacements;
  TEST_CHECK((const void *)name != test_user_ram);
  TEST_CHECK(name != kernel_name && privilege == expected_privilege);
  TEST_CHECK(name[0] == (current_task.privilege == T_KERNEL ? 'k' : 'x'));
  TEST_CHECK(name[1] == 0);
  TEST_CHECK((uintptr_t)entry == 0x1235u);
  TEST_CHECK(param == &test_user_ram[8]);
}

int pTask_Entry_Is_Valid(task_entry_t entry) {
  ++entry_checks;
  checked_entry = (uintptr_t)entry;
  return (checked_entry & 1u) != 0;
}
uint32_t pSystem_Call(uint32_t sysnum) {
  (void)sysnum;
  return 0;
}
uint32_t pIRQ_Save(void) { return 0; }
void pIRQ_Restore(uint32_t state) { (void)state; }
critical_state_t Enter_Critical(void) { return pIRQ_Save(); }
void Exit_Critical(critical_state_t state) { pIRQ_Restore(state); }
uint32_t pGet_Tick(void) { return 101; }

sync_result_t Kernel_Mutex_Lock(mutex_t *mutex) {
  (void)mutex;
  mutex_lock_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Mutex_Unlock(mutex_t *mutex) {
  (void)mutex;
  mutex_unlock_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Mutex_Try_Lock(mutex_t *mutex) {
  (void)mutex;
  mutex_try_lock_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Semaphore_Counter_Take(semaphore_counter_t *sem) {
  captured_semaphore = sem;
  semaphore_take_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Semaphore_Counter_Give(semaphore_counter_t *sem) {
  captured_semaphore = sem;
  semaphore_give_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Event_Wait(event_t *evt, event_wait_bits_t mask,
                                event_flag_bits_t flags) {
  captured_event = evt;
  captured_event_mask = mask;
  captured_event_wait_flags = flags;
  event_wait_calls++;
  return S_SUCCESS;
}
sync_result_t Kernel_Event_Signal(event_t *evt, event_wait_bits_t mask,
                                  event_signal_flag_bits_t flags) {
  captured_event = evt;
  captured_event_mask = mask;
  captured_event_signal_flags = flags;
  event_signal_calls++;
  return S_SUCCESS;
}
event_wait_bits_t Kernel_Event_Clear_Bits(event_t *evt,
                                          event_wait_bits_t mask) {
  captured_event = evt;
  captured_event_mask = mask;
  event_clear_calls++;
  return 0xA5u;
}

size_t Read_Fd(int fd, void *buf, size_t len) {
  captured_fd = fd;
  captured_buffer = buf;
  captured_length = len;
  read_fd_calls++;
  return 23;
}
size_t Write_Fd(int fd, const void *buf, size_t len) {
  captured_fd = fd;
  captured_const_buffer = buf;
  captured_length = len;
  write_fd_calls++;
  return 17;
}
eos_err_code_t Close_Fd(int fd) {
  captured_fd = fd;
  return EOS_ERR_IO;
}
off_t Seek_Fd(int fd, off_t offset, enum seek_mode whence) {
  (void)fd;
  (void)whence;
  return offset;
}
enum fd_type Get_Type_Fd(int fd) {
  return fd == 7 ? FD_TYPE_FILE : FD_TYPE_INVALID;
}
void *Get_Context_Fd(int fd) { return fd == 7 ? &test_file : 0; }
int Open_Fd(const char *path, fs_open_flags flags) {
  size_t i = 0;
  while (path[i] != '\0' && i < sizeof(opened_path) - 1) {
    opened_path[i] = path[i];
    i++;
  }
  opened_path[i] = '\0';
  opened_flags = flags;
  open_fd_calls++;
  return 7;
}
eos_err_code_t FS_Close(struct fs_file *file) {
  (void)file;
  return EOS_ERR_OK;
}
size_t FS_Read(struct fs_file *file, void *buf, size_t len) {
  (void)file;
  (void)buf;
  (void)len;
  return 0;
}
size_t FS_Write(struct fs_file *file, const void *buf, size_t len) {
  (void)file;
  (void)buf;
  (void)len;
  return 0;
}
eos_err_code_t FS_Sync(struct fs_file *file) {
  (void)file;
  return EOS_ERR_OK;
}
off_t FS_Seek(struct fs_file *file, off_t offset, enum seek_mode whence) {
  (void)file;
  (void)offset;
  (void)whence;
  return 0;
}

rm_handle_t Kernel_RM_Acquire(rm_resource_id_t id, uint32_t access) {
  captured_rm_id = id;
  captured_rm_access = access;
  rm_acquire_calls++;
  return 9;
}

eos_err_code_t Kernel_RM_Release(rm_handle_t handle) {
  captured_rm_handle = handle;
  rm_release_calls++;
  return EOS_ERR_OK;
}

eos_err_code_t Kernel_RM_GPIO_Configure(rm_handle_t handle, rm_gpio_mode_t mode,
                                        rm_gpio_pull_t pull,
                                        rm_gpio_speed_t speed) {
  captured_rm_handle = handle;
  captured_rm_mode = mode;
  captured_rm_pull = pull;
  captured_rm_speed = speed;
  rm_configure_calls++;
  return EOS_ERR_OK;
}

void Syscall_Handler(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                     uint32_t arg2, uint32_t arg3, uint32_t *ret);

static void Test_Open_Path_Bounds(void) {
  uint32_t result;
  const char kernel_path[] = "/outside-user-memory";

  test_user_ram[8] = '/';
  test_user_ram[9] = 'u';
  test_user_ram[10] = 's';
  test_user_ram[11] = 'r';
  test_user_ram[12] = '\0';
  Syscall_Handler(SYSCALL_OPEN, (uint32_t)(uintptr_t)&test_user_ram[8],
                  FS_O_RDWR | FS_O_CREAT, 0, 0, &result);
  TEST_CHECK(result == 7);
  TEST_CHECK(open_fd_calls == 1);
  TEST_CHECK(opened_path[0] == '/' && opened_path[1] == 'u' &&
             opened_path[2] == 's' && opened_path[3] == 'r' &&
             opened_path[4] == '\0');
  TEST_CHECK(opened_flags == (FS_O_RDWR | FS_O_CREAT));
  Syscall_Handler(SYSCALL_CLOSE, 7, 0, 0, 0, &result);
  TEST_CHECK(captured_fd == 7 && result == (uint32_t)EOS_ERR_IO);

  Syscall_Handler(SYSCALL_OPEN, 0, FS_O_READ, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             open_fd_calls == 1);
  Syscall_Handler(SYSCALL_OPEN, (uint32_t)(uintptr_t)kernel_path, FS_O_READ, 0,
                  0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_FAULT && open_fd_calls == 1);

  for (uint32_t i = 0; i < USER_RAM_SIZE; i++) test_user_ram[i] = 'x';
  Syscall_Handler(SYSCALL_OPEN, (uint32_t)(uintptr_t)test_user_ram, FS_O_READ,
                  0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             open_fd_calls == 1);

  test_user_ram[USER_RAM_SIZE - 1] = '\0';
  Syscall_Handler(SYSCALL_OPEN,
                  (uint32_t)(uintptr_t)&test_user_ram[USER_RAM_SIZE - 1],
                  FS_O_READ, 0, 0, &result);
  TEST_CHECK(result == 7 && open_fd_calls == 2);
  TEST_CHECK(opened_path[0] == '\0');
}

static void Test_Read_Write_Ranges(void) {
  uint32_t result;
  uint8_t external_buffer[8];
  uint8_t *user_buffer = &test_user_ram[32];

  Syscall_Handler(SYSCALL_READ, 2, (uint32_t)(uintptr_t)user_buffer, 8, 0,
                  &result);
  TEST_CHECK(result == 23 && read_fd_calls == 1);
  TEST_CHECK(captured_fd == 2 && captured_buffer == user_buffer &&
             captured_length == 8);

  Syscall_Handler(SYSCALL_READ, 2,
                  (uint32_t)(uintptr_t)&test_user_ram[USER_RAM_SIZE - 1], 2, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_FAULT && read_fd_calls == 1);
  Syscall_Handler(SYSCALL_READ, 2, (uint32_t)(uintptr_t)external_buffer, 1, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_FAULT && read_fd_calls == 1);

  Syscall_Handler(SYSCALL_READ, 2, 0, 0, 0, &result);
  TEST_CHECK(result == 23 && read_fd_calls == 2);
  TEST_CHECK(captured_buffer == 0 && captured_length == 0);

  Syscall_Handler(SYSCALL_WRITE, 4, (uint32_t)(uintptr_t)user_buffer, 8, 0,
                  &result);
  TEST_CHECK(result == 17 && write_fd_calls == 1);
  TEST_CHECK(captured_fd == 4 && captured_const_buffer == user_buffer &&
             captured_length == 8);
  Syscall_Handler(SYSCALL_WRITE, 4,
                  (uint32_t)(uintptr_t)&test_user_ram[USER_RAM_SIZE - 1], 2, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_FAULT && write_fd_calls == 1);
  Syscall_Handler(SYSCALL_WRITE, 4, (uint32_t)(uintptr_t)external_buffer, 1, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_FAULT && write_fd_calls == 1);
  Syscall_Handler(SYSCALL_WRITE, 4, 0, 0, 0, &result);
  TEST_CHECK(result == 17 && write_fd_calls == 2);
  TEST_CHECK(captured_const_buffer == NULL && captured_length == 0);
}

static void Test_Synchronization_Pointer_Range(void) {
  uint32_t result;
  semaphore_counter_t *user_semaphore =
      (semaphore_counter_t *)&test_user_ram[16];
  uint32_t calls_before = mutex_lock_calls;
  Syscall_Handler(SYSCALL_MUTEX_LOCK, (uint32_t)(uintptr_t)&test_user_ram[16],
                  0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK &&
             mutex_lock_calls == calls_before + 1);

  Syscall_Handler(SYSCALL_MUTEX_UNLOCK, (uint32_t)(uintptr_t)&test_user_ram[16],
                  0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && mutex_unlock_calls == 1);
  Syscall_Handler(SYSCALL_MUTEX_TRY_LOCK,
                  (uint32_t)(uintptr_t)&test_user_ram[16], 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && mutex_try_lock_calls == 1);

  Syscall_Handler(SYSCALL_MUTEX_LOCK,
                  (uint32_t)(uintptr_t)&current_task.task_mutex, 0, 0, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(mutex_lock_calls == calls_before + 1);

  uintptr_t misaligned = (uintptr_t)&test_user_ram[17];
  Syscall_Handler(SYSCALL_MUTEX_LOCK, misaligned, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_lock_calls == calls_before + 1);
  Syscall_Handler(SYSCALL_MUTEX_UNLOCK, misaligned, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_unlock_calls == 1);
  Syscall_Handler(SYSCALL_MUTEX_TRY_LOCK, misaligned, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_try_lock_calls == 1);

  Syscall_Handler(SYSCALL_MUTEX_LOCK, 0, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_lock_calls == calls_before + 1);
  Syscall_Handler(SYSCALL_MUTEX_UNLOCK, 0, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_unlock_calls == 1);
  Syscall_Handler(SYSCALL_MUTEX_TRY_LOCK, 0, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             mutex_try_lock_calls == 1);

  Syscall_Handler(SYSCALL_SEMAPHORE_TAKE, (uint32_t)(uintptr_t)user_semaphore,
                  0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && semaphore_take_calls == 1);
  TEST_CHECK(captured_semaphore == user_semaphore);
  Syscall_Handler(SYSCALL_SEMAPHORE_GIVE, (uint32_t)(uintptr_t)user_semaphore,
                  0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && semaphore_give_calls == 1);
  TEST_CHECK(captured_semaphore == user_semaphore);

  Syscall_Handler(SYSCALL_SEMAPHORE_TAKE,
                  (uint32_t)(uintptr_t)&current_task.task_mutex, 0, 0, 0,
                  &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             semaphore_take_calls == 1);
  Syscall_Handler(SYSCALL_SEMAPHORE_GIVE, 0, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             semaphore_give_calls == 1);
}

static void Test_Event_Syscalls(void) {
  uint32_t result;
  event_t *user_event = (event_t *)&test_user_ram[16];
  event_t *partial_event =
      (event_t *)&test_user_ram[USER_RAM_SIZE - sizeof(event_t) + 1];
  event_t *unaligned_event = (event_t *)&test_user_ram[17];
  event_wait_bits_t *previous_mask = (event_wait_bits_t *)&test_user_ram[64];
  uint32_t wait_calls_before = event_wait_calls;
  uint32_t signal_calls_before = event_signal_calls;
  uint32_t clear_calls_before = event_clear_calls;

  Syscall_Handler(SYSCALL_EVENT_WAIT, (uint32_t)(uintptr_t)user_event, 5,
                  EVENT_FLAG_WAIT_ALL, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK &&
             event_wait_calls == wait_calls_before + 1);
  TEST_CHECK(captured_event == user_event && captured_event_mask == 5 &&
             captured_event_wait_flags == EVENT_FLAG_WAIT_ALL);

  Syscall_Handler(SYSCALL_EVENT_WAIT,
                  (uint32_t)(uintptr_t)&current_task.task_mutex, 5,
                  EVENT_FLAG_NONE, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_wait_calls == wait_calls_before + 1);
  Syscall_Handler(SYSCALL_EVENT_WAIT, (uint32_t)(uintptr_t)partial_event, 5,
                  EVENT_FLAG_NONE, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_wait_calls == wait_calls_before + 1);
  Syscall_Handler(SYSCALL_EVENT_WAIT, (uint32_t)(uintptr_t)unaligned_event, 5,
                  EVENT_FLAG_NONE, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_wait_calls == wait_calls_before + 1);

  Syscall_Handler(SYSCALL_EVENT_SIGNAL, (uint32_t)(uintptr_t)user_event, 3,
                  EVENT_SIGNAL_FLAG_WAKE_ONE, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK &&
             event_signal_calls == signal_calls_before + 1);
  TEST_CHECK(captured_event == user_event && captured_event_mask == 3 &&
             captured_event_signal_flags == EVENT_SIGNAL_FLAG_WAKE_ONE);

  Syscall_Handler(SYSCALL_EVENT_CLEAR_BITS, (uint32_t)(uintptr_t)user_event, 3,
                  (uint32_t)(uintptr_t)previous_mask, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK &&
             event_clear_calls == clear_calls_before + 1);
  TEST_CHECK(captured_event == user_event && captured_event_mask == 3);
  TEST_CHECK(*previous_mask == 0xA5u);

  Syscall_Handler(SYSCALL_EVENT_CLEAR_BITS, (uint32_t)(uintptr_t)user_event, 3,
                  (uint32_t)(uintptr_t)&result, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_clear_calls == clear_calls_before + 1);
  Syscall_Handler(SYSCALL_EVENT_CLEAR_BITS, (uint32_t)(uintptr_t)user_event, 3,
                  (uint32_t)(uintptr_t)&test_user_ram[17], 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_clear_calls == clear_calls_before + 1);
  Syscall_Handler(SYSCALL_EVENT_CLEAR_BITS, (uint32_t)(uintptr_t)user_event, 3,
                  (uint32_t)(uintptr_t)&test_user_ram[65], 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_INVALID_ARGUMENT &&
             event_clear_calls == clear_calls_before + 1);
}

static void Test_Resource_Manager_Syscalls(void) {
  uint32_t result;

  Syscall_Handler(SYSCALL_RM_ACQUIRE, RM_GPIO_LED0,
                  RM_ACCESS_READ | RM_ACCESS_WRITE, 0, 0, &result);
  TEST_CHECK(result == 9 && captured_rm_id == RM_GPIO_LED0 &&
             captured_rm_access == (RM_ACCESS_READ | RM_ACCESS_WRITE));
  TEST_CHECK(rm_acquire_calls == 1);

  Syscall_Handler(SYSCALL_RM_RELEASE, 9, 0, 0, 0, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && captured_rm_handle == 9);
  TEST_CHECK(rm_release_calls == 1);

  Syscall_Handler(SYSCALL_RM_GPIO_CONFIGURE, 9, RM_GPIO_OUTPUT_PUSH_PULL,
                  RM_GPIO_PULL_UP, RM_GPIO_SPEED_HIGH, &result);
  TEST_CHECK(result == (uint32_t)EOS_ERR_OK && captured_rm_handle == 9);
  TEST_CHECK(captured_rm_mode == RM_GPIO_OUTPUT_PUSH_PULL &&
             captured_rm_pull == RM_GPIO_PULL_UP &&
             captured_rm_speed == RM_GPIO_SPEED_HIGH);
  TEST_CHECK(rm_configure_calls == 1);
}

static void Test_Sleep_Syscall(void) {
  uint32_t calls_before = task_sleep_calls;
  uint32_t result;

  Syscall_Handler(SYSCALL_SLEEP, 7, 0, 0, 0, &result);
  TEST_CHECK(task_sleep_calls == calls_before + 1);
  TEST_CHECK(captured_sleep_ticks == 7);
}

static void Test_Execution(void) {
  uint32_t result = SYSCALL_EXECUTE;
  current_task.state = T_RUNNING;
  current_task.privilege = T_USER;
  expected_privilege = T_USER;
  test_user_ram[0] = 'x';
  test_user_ram[1] = 0;
  uintptr_t name = (uintptr_t)test_user_ram;
  uintptr_t param = (uintptr_t)&test_user_ram[8];
  const uint32_t invalid[] = {T_KERNEL, 2u, 0x100u, 0x101u, 0x80000100u};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    Syscall_Handler(SYSCALL_EXECUTE, name, 0x1235u, param, invalid[i], &result);
    TEST_CHECK(entry_checks == 0 && replacements == 0);
    TEST_CHECK(result == SYSCALL_EXECUTE);
    TEST_CHECK(current_task.state == T_RUNNING);
  }
  Syscall_Handler(SYSCALL_EXECUTE, name, 0x1234u, param, T_USER, &result);
  TEST_CHECK(entry_checks == 1 && checked_entry == 0x1234u);
  Syscall_Handler(SYSCALL_EXECUTE, 0, 0x1235u, param, T_USER, &result);
  TEST_CHECK(replacements == 0);
  Syscall_Handler(SYSCALL_EXECUTE, name, 0x1235u, param, T_USER, &result);
  TEST_CHECK(replacements == 1 && result == SYSCALL_EXECUTE);
  Syscall_Handler(SYSCALL_EXECUTE, (uintptr_t)kernel_name, 0x1235u, param,
                  T_USER, &result);
  TEST_CHECK(replacements == 1);
  current_task.privilege = T_KERNEL;
  char unterminated[TASK_NAME_MAX_SIZE];
  for (size_t i = 0; i < sizeof(unterminated); ++i) unterminated[i] = 'k';
  Syscall_Handler(SYSCALL_EXECUTE, 0, 0x1235u, param, T_KERNEL, &result);
  Syscall_Handler(SYSCALL_EXECUTE, (uintptr_t)unterminated, 0x1235u, param,
                  T_KERNEL, &result);
  TEST_CHECK(replacements == 1);
  expected_privilege = T_KERNEL;
  Syscall_Handler(SYSCALL_EXECUTE, (uintptr_t)kernel_name, 0x1235u, param,
                  T_KERNEL, &result);
  TEST_CHECK(replacements == 2 && result == SYSCALL_EXECUTE);
  expected_privilege = T_USER;
  Syscall_Handler(SYSCALL_EXECUTE, (uintptr_t)kernel_name, 0x1235u, param,
                  T_USER, &result);
  TEST_CHECK(replacements == 3 && result == SYSCALL_EXECUTE);
  current_task.privilege = T_USER;
}

static unsigned load_calls;

eos_err_code_t ENX_Start_Loading(const char *filename, user_slot_t slot,
                                 enx_result_t *output) {
  TEST_CHECK(filename == (const char *)&test_user_ram[USER_RAM_SIZE - 2]);
  TEST_CHECK(slot == LOAD_SLOT0 && (void *)output == test_user_ram);
  ++load_calls;
  return EOS_ERR_OK;
}

static void Test_Load_Path_Bounds(void) {
  uint32_t result;
  uintptr_t output = (uintptr_t)test_user_ram;
  uintptr_t path = output + USER_RAM_SIZE - 2;
  test_user_ram[USER_RAM_SIZE - 2] = 'x';
  test_user_ram[USER_RAM_SIZE - 1] = 0;
  Syscall_Handler(SYSCALL_LOAD_TASK, path, LOAD_SLOT0, output, 0, &result);
  TEST_CHECK(result == EOS_ERR_OK && load_calls == 1);
  test_user_ram[USER_RAM_SIZE - 1] = 'x';
  Syscall_Handler(SYSCALL_LOAD_TASK, path, LOAD_SLOT0, output, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_NOT_PERMITTED && load_calls == 1);
  Syscall_Handler(SYSCALL_LOAD_TASK, UINT32_MAX, LOAD_SLOT0, output, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_NOT_PERMITTED && load_calls == 1);
  for (size_t i = 0; i < USER_RAM_SIZE; ++i) test_user_ram[i] = 'x';
  Syscall_Handler(SYSCALL_LOAD_TASK, output, LOAD_SLOT0, output, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_INVALID_ARGUMENT && load_calls == 1);
  TEST_CHECK(current_task.state == T_RUNNING && open_fd_calls == 0);
}

static void Test_Slot_Buffers(void) {
  static const char path[] __attribute__((section(".test_slot"))) =
      "example.txt";
  const region_t text = {0x08004000u, 0x4000u};
  const region_t data = {0x2001a000u, 0x2000u};
  const region_t guard = {0x2001a100u, GUARD_REGION_SIZE};
  current_task.regions = (mpu_regions_t){
      .text = text, .data = data, .stack = {guard.base + guard.size, 0x1e00u}};
  TEST_CHECK(!pMpu_Set_Region(&current_task.text, &text, MPU_ACC_FULL_RO_X));
  TEST_CHECK(!pMpu_Set_Region(&current_task.data, &data, MPU_ACC_FULL_RW));
  TEST_CHECK(!pMpu_Set_Region(&current_task.stack_guard, &guard, MPU_ACC_NONE));

  uint32_t result;
  unsigned writes = write_fd_calls;
  Syscall_Handler(SYSCALL_WRITE, 4, text.base + 0x44, 14, 0, &result);
  TEST_CHECK(result == 17 && write_fd_calls == writes + 1);
  Syscall_Handler(SYSCALL_WRITE, 4, 0x08020000u, 1, 0, &result);
  TEST_CHECK(result == 17 && write_fd_calls == writes + 2);
  const uintptr_t invalid[] = {text.base - 1,
                               text.base + text.size - 1,
                               0x08008000u,
                               0x08024000u,
                               guard.base - 1,
                               guard.base,
                               data.base + data.size - 1,
                               UINTPTR_MAX};
  for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
    Syscall_Handler(SYSCALL_WRITE, 4, invalid[i], 2, 0, &result);
    TEST_CHECK((int32_t)result == EOS_ERR_FAULT &&
               write_fd_calls == writes + 2);
  }
  Syscall_Handler(SYSCALL_READ, 2, text.base, 1, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_FAULT);
  Syscall_Handler(SYSCALL_READ, 2, guard.base, 1, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_FAULT);
  Syscall_Handler(SYSCALL_READ, 2, guard.base + guard.size, 1, 0, &result);
  TEST_CHECK(result == 23);
  unsigned reads = read_fd_calls;
  const uintptr_t denied[] = {guard.base - 1, guard.base + guard.size - 1,
                              data.base + data.size, 0x08020000u};
  for (size_t i = 0; i < sizeof(denied) / sizeof(denied[0]); ++i) {
    Syscall_Handler(SYSCALL_READ, 2, denied[i], 2, 0, &result);
    TEST_CHECK((int32_t)result == EOS_ERR_FAULT && read_fd_calls == reads);
  }
  Syscall_Handler(SYSCALL_READ, 2, data.base, guard.base - data.base, 0,
                  &result);
  TEST_CHECK(result == 23 && read_fd_calls == reads + 1);
  Syscall_Handler(SYSCALL_WRITE, 4, text.base, text.size, 0, &result);
  TEST_CHECK(result == 17 && write_fd_calls == writes + 3);
  Syscall_Handler(SYSCALL_WRITE, 4, text.base, UINT32_MAX, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_FAULT && write_fd_calls == writes + 3);

  // The linker places this string in USER1, outside the active USER0 slot.
  unsigned opens = open_fd_calls;
  Syscall_Handler(SYSCALL_OPEN, (uintptr_t)path, FS_O_READ, 0, 0, &result);
  TEST_CHECK((int32_t)result == EOS_ERR_FAULT && open_fd_calls == opens);
  current_task.regions.text.base = 0x08008000u;
  TEST_CHECK(!pMpu_Set_Region(&current_task.text, &current_task.regions.text,
                              MPU_ACC_FULL_RO_X));
  Syscall_Handler(SYSCALL_OPEN, (uintptr_t)path, FS_O_READ, 0, 0, &result);
  TEST_CHECK(result == 7 && open_fd_calls == opens + 1);
  for (size_t i = 0; i < sizeof(path); ++i)
    TEST_CHECK(opened_path[i] == path[i]);
}

int main(void) {
  const region_t ram = {(uintptr_t)test_user_ram, USER_RAM_SIZE};
  TEST_CHECK(!pMpu_Set_Region(&current_task.data, &ram, MPU_ACC_FULL_RW));
  current_task.regions.data = ram;
  current_task.regions.stack = ram;
  current_task.tid = 5;
  uint32_t wait_result = 0;
  Syscall_Handler(SYSCALL_WAIT, 42, 0, 0, 0, &wait_result);
  TEST_CHECK((int32_t)wait_result == EOS_ERR_BUSY);
  Test_Execution();
  Test_Load_Path_Bounds();
  Test_Open_Path_Bounds();
  Test_Read_Write_Ranges();
  Test_Synchronization_Pointer_Range();
  Test_Event_Syscalls();
  Test_Resource_Manager_Syscalls();
  Test_Sleep_Syscall();
  Test_Slot_Buffers();
  TEST_PASS("syscall handler tests passed");
}
