#include <stdint.h>

#include "fs.h"
#include "kernel/fd.h"
#include "kernel/resource_manager.h"
#include "kernel/sync.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "portable/uart.h"
#include "test_support.h"

static task_t task_a;
static task_t task_b;
static task_t *current_task;
static void *last_context;
static void *last_buffer;
static const void *last_const_buffer;
static size_t last_length;
static uint32_t queue_write_calls;
static uint32_t direct_write_calls;
static uint32_t read_calls;
static int file_read_result = 5;
static int file_write_result = 6;

static unsigned file_closes;
static unsigned gpio_closes;
static rm_resource_id_t released_gpio;
static eos_err_code_t close_result;
static int locked;

void Kernel_RM_Close_Resource(rm_resource_id_t id) {
  TEST_CHECK(!locked);
  released_gpio = id;
  gpio_closes++;
}

task_t *Get_Current_Task(void) { return current_task; }

sync_result_t Kernel_Mutex_Lock(mutex_t *mutex) {
  TEST_CHECK(mutex && !locked);
  locked = 1;
  return S_SUCCESS;
}

sync_result_t Kernel_Mutex_Unlock(mutex_t *mutex) {
  TEST_CHECK(mutex && locked);
  locked = 0;
  return S_SUCCESS;
}

struct fs_file {
  uint32_t marker;
};

static struct fs_file image;

struct fs_file *FS_Open(const char *path, fs_open_flags flags) {
  TEST_CHECK(!locked && (flags & FS_O_READ));
  return path[0] ? &image : 0;
}

size_t FS_Read(struct fs_file *file, void *buf, size_t len) {
  last_context = file;
  last_buffer = buf;
  last_length = len;
  read_calls++;
  return file_read_result;
}

size_t FS_Write(struct fs_file *file, const void *buf, size_t len) {
  last_context = file;
  last_const_buffer = buf;
  last_length = len;
  return file_write_result;
}

eos_err_code_t FS_Close(struct fs_file *file) {
  TEST_CHECK(!locked && file);
  last_context = file;
  file_closes++;
  return close_result;
}

off_t FS_File_Size(struct fs_file *file) {
  (void)file;
  return 0;
}

off_t FS_Seek(struct fs_file *file, off_t offset, enum seek_mode whence) {
  (void)file;
  (void)whence;
  return offset;
}

size_t Uart_Queue_Write_Buffer(const void *buf, size_t len) {
  last_buffer = (void *)buf;
  last_length = len;
  queue_write_calls++;
  return len;
}

size_t Uart_Write_Direct(const void *buf, size_t len) {
  last_const_buffer = buf;
  last_length = len;
  direct_write_calls++;
  return len;
}

uint32_t pUART_Receive(uart_channel_t channel, uint8_t *buf, size_t len) {
  (void)channel;
  last_buffer = buf;
  last_length = len;
  read_calls++;
  return (uint32_t)len;
}

static void Test_Standard_Descriptors(void) {
  uint8_t input[4];
  const char output[] = "out";

  TEST_CHECK(Get_Type_Fd(FD_STDIN) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDERR) == FD_TYPE_UART_DIRECT);
  void *ctx = &input;
  TEST_CHECK(Get_Fd_Context(FD_STDOUT, FD_TYPE_UART_QUEUE, 0, &ctx) ==
             EOS_ERR_OK);
  TEST_CHECK(ctx == 0);

  read_calls = 0;
  TEST_CHECK(Read_Fd(FD_STDIN, input, sizeof(input)) == sizeof(input));
  TEST_CHECK(last_buffer == input && last_length == sizeof(input));
  TEST_CHECK(read_calls == 1);
  TEST_CHECK(Read_Fd(FD_STDOUT, input, sizeof(input)) ==
             (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(FD_STDIN, output, sizeof(output)) ==
             (size_t)EOS_ERR_BAD_FD);

  queue_write_calls = 0;
  direct_write_calls = 0;
  TEST_CHECK(Write_Fd(FD_STDOUT, output, sizeof(output)) == sizeof(output));
  TEST_CHECK(queue_write_calls == 1 && direct_write_calls == 0);
  TEST_CHECK(Write_Fd(FD_STDERR, output, sizeof(output)) == sizeof(output));
  TEST_CHECK(direct_write_calls == 1 && queue_write_calls == 1);
  TEST_CHECK(last_const_buffer == output && last_length == sizeof(output));
  TEST_CHECK(Close_Fd(FD_STDIN) == EOS_ERR_OK);
  TEST_CHECK(Get_Type_Fd(FD_STDIN) == FD_TYPE_INVALID);
  TEST_CHECK(Read_Fd(FD_STDIN, input, sizeof(input)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(FD_STDOUT) == EOS_ERR_OK);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_INVALID);
  TEST_CHECK(Write_Fd(FD_STDOUT, output, sizeof(output)) ==
             (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(FD_STDERR) == EOS_ERR_OK);
  TEST_CHECK(Get_Type_Fd(FD_STDERR) == FD_TYPE_INVALID);
  TEST_CHECK(Write_Fd(FD_STDERR, output, sizeof(output)) ==
             (size_t)EOS_ERR_BAD_FD);

  Init_Fd_Table();
  TEST_CHECK(Get_Type_Fd(FD_STDIN) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_UART_QUEUE);
  TEST_CHECK(Get_Type_Fd(FD_STDERR) == FD_TYPE_UART_DIRECT);
}

static void Test_Allocated_Descriptors(void) {
  uint8_t bytes[8];
  void *ctx;
  int context = 27;

  TEST_CHECK(Alloc_Fd(FD_TYPE_INVALID, FDFL_READABLE, &context) == -1);
  TEST_CHECK(Alloc_Fd((enum fd_type)99, FDFL_READABLE, &context) == -1);
  current_task = 0;
  TEST_CHECK(Alloc_Fd(FD_TYPE_FILE, FDFL_READABLE, &context) == -1);
  current_task = &task_a;

  int fd = Alloc_Fd(FD_TYPE_FILE, FDFL_READABLE | FDFL_WRITABLE, &context);
  TEST_CHECK(fd == 3);
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_FILE);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_OK);
  TEST_CHECK(ctx == &context);
  TEST_CHECK(Read_Fd(fd, bytes, sizeof(bytes)) == (uint32_t)file_read_result);
  TEST_CHECK(last_context == &context && last_buffer == bytes);
  TEST_CHECK(last_length == sizeof(bytes));
  TEST_CHECK(Write_Fd(fd, bytes, sizeof(bytes)) == (uint32_t)file_write_result);
  TEST_CHECK(last_context == &context && last_const_buffer == bytes);

  current_task = &task_b;
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_BAD_HANDLE);
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_INVALID);
  TEST_CHECK(Read_Fd(fd, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(fd, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_BAD_FD);

  current_task = &task_a;
  TEST_CHECK(Read_Fd(fd, 0, 1) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(fd, 0, 1) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Read_Fd(fd, 0, 0) == (uint32_t)file_read_result);
  TEST_CHECK(last_buffer == 0 && last_length == 0);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_OK);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_BAD_FD);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_BAD_HANDLE);
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_INVALID);
  TEST_CHECK(Read_Fd(fd, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(fd, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(-1) == EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(FD_NUM) == EOS_ERR_BAD_FD);
  TEST_CHECK(Read_Fd(-1, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(FD_NUM, bytes, sizeof(bytes)) == (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Get_Fd_Context(-1, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_BAD_HANDLE);
  TEST_CHECK(Get_Type_Fd(FD_NUM) == FD_TYPE_INVALID);

  int read_only = Alloc_Fd(FD_TYPE_FILE, FDFL_READABLE, &context);
  TEST_CHECK(read_only == 3);
  TEST_CHECK(Read_Fd(read_only, bytes, sizeof(bytes)) ==
             (uint32_t)file_read_result);
  TEST_CHECK(Write_Fd(read_only, bytes, sizeof(bytes)) ==
             (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(read_only) == EOS_ERR_OK);

  int write_only = Alloc_Fd(FD_TYPE_FILE, FDFL_WRITABLE, &context);
  TEST_CHECK(write_only == 3);
  TEST_CHECK(Read_Fd(write_only, bytes, sizeof(bytes)) ==
             (size_t)EOS_ERR_BAD_FD);
  TEST_CHECK(Write_Fd(write_only, bytes, sizeof(bytes)) ==
             (uint32_t)file_write_result);
  TEST_CHECK(Close_Fd(write_only) == EOS_ERR_OK);

  int global_fd = Alloc_Fd(FD_TYPE_FILE, FDFL_GLOBAL | FDFL_READABLE, &context);
  TEST_CHECK(global_fd == 3);
  current_task = &task_b;
  TEST_CHECK(Get_Fd_Context(global_fd, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_OK);
  TEST_CHECK(ctx == &context);
  TEST_CHECK(Close_Fd(global_fd) == EOS_ERR_OK);
  current_task = &task_a;
}

static void Test_Exhaustion_And_Standard_Reinitialization(void) {
  int allocated[FD_NUM];
  uint32_t count = 0;
  while (count < FD_NUM) {
    int fd = Alloc_Fd(FD_TYPE_UART_QUEUE, 0, 0);
    if (fd < 0) break;
    allocated[count++] = fd;
  }
  TEST_CHECK(count == FD_NUM - 3);
  unsigned before = file_closes;
  TEST_CHECK(Open_Fd("demo.enx", FS_O_READ) == EOS_ERR_NO_MEM);
  TEST_CHECK(file_closes == before + 1 && last_context == &image);
  TEST_CHECK(Alloc_Fd(FD_TYPE_UART_QUEUE, 0, 0) == -1);
  for (uint32_t i = 0; i < count; i++)
    TEST_CHECK(Close_Fd(allocated[i]) == EOS_ERR_OK);

  uint8_t probe;
  void *ctx;
  int context = 42;
  int fd = Alloc_Fd(FD_TYPE_FILE, FDFL_READABLE, &context);
  TEST_CHECK(fd == 3);

  Init_Fd_Table();
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_FILE);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, 0, &ctx) == EOS_ERR_OK);
  TEST_CHECK(ctx == &context);
  TEST_CHECK(Read_Fd(fd, &probe, sizeof(probe)) == (uint32_t)file_read_result);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_OK);
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_INVALID);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_UART_QUEUE);
}

static void Test_Open_Fd(void) {
  TEST_CHECK(Open_Fd("", FS_O_READ) == EOS_ERR_NO_ENTRY);
  int fd = Open_Fd("demo.enx", FS_O_READ);
  void *ctx = 0;
  TEST_CHECK(fd >= 3);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, FDFL_READABLE, &ctx) ==
             EOS_ERR_OK);
  TEST_CHECK(ctx == &image);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, FDFL_WRITABLE, &ctx) ==
             EOS_ERR_BAD_HANDLE);
  current_task = &task_b;
  TEST_CHECK(Get_Type_Fd(fd) == FD_TYPE_INVALID);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_BAD_FD);
  current_task = &task_a;
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_OK);
  fd = Open_Fd("data", FS_O_RDWR | FS_O_CREAT);
  TEST_CHECK(Get_Fd_Context(fd, FD_TYPE_FILE, FDFL_READABLE | FDFL_WRITABLE,
                            &ctx) == EOS_ERR_OK);
  TEST_CHECK(ctx == &image && Close_Fd(fd) == EOS_ERR_OK);
}

static void Test_Close_And_Release(void) {
  int file;
  file_closes = gpio_closes = 0;
  int fd = Alloc_Fd(FD_TYPE_FILE, FDFL_WRITABLE, &file);
  TEST_CHECK(fd >= 3);
  close_result = EOS_ERR_IO;
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_IO);
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_BAD_FD);
  TEST_CHECK(file_closes == 1 && last_context == &file);
  close_result = EOS_ERR_OK;

  int gpio = Alloc_Fd(FD_TYPE_RM_GPIO, FDFL_READABLE, (void *)7);
  TEST_CHECK(gpio == fd);
  TEST_CHECK(Close_Fd(gpio) == EOS_ERR_OK);
  TEST_CHECK(Close_Fd(gpio) == EOS_ERR_BAD_FD);
  TEST_CHECK(gpio_closes == 1 && released_gpio == 7);

  fd = Alloc_Fd(FD_TYPE_FILE, FDFL_READABLE, &file);
  gpio = Alloc_Fd(FD_TYPE_RM_GPIO, FDFL_READABLE, (void *)9);
  TEST_CHECK(fd >= 3 && gpio >= 3);
  current_task = &task_b;
  int other = Alloc_Fd(FD_TYPE_UART_DIRECT, FDFL_WRITABLE, 0);
  TEST_CHECK(Close_Fd(gpio) == EOS_ERR_BAD_FD);
  Fd_Release_Task(task_a.tid);
  Fd_Release_Task(task_a.tid);
  TEST_CHECK(file_closes == 2 && gpio_closes == 2 && released_gpio == 9);
  TEST_CHECK(Close_Fd(other) == EOS_ERR_OK);
  current_task = &task_a;
  TEST_CHECK(Close_Fd(fd) == EOS_ERR_BAD_FD);
  TEST_CHECK(Close_Fd(gpio) == EOS_ERR_BAD_FD);
  TEST_CHECK(Get_Type_Fd(FD_STDOUT) == FD_TYPE_UART_QUEUE);
}

int main(void) {
  task_a.tid = 1;
  task_b.tid = 2;
  current_task = &task_a;
  Init_Fd_Table();
  Test_Standard_Descriptors();
  TEST_CHECK(file_closes == 0 && gpio_closes == 0);
  Test_Allocated_Descriptors();
  Test_Open_Fd();
  Test_Close_And_Release();
  Test_Exhaustion_And_Standard_Reinitialization();
  TEST_PASS("fd tests passed");
}
