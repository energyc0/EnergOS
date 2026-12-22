#include "kernel/fd.h"

#include <stdint.h>

#include "example/build/generated/public_include/user/typedefs.h"
#include "kassert.h"
#include "resource_manager.h"
#include "task.h"
#include "typedefs.h"
#include "uart_queue.h"
#include "kernel_config.h"
#include "fs.h"
#include "portable/rm_gpio.h"
#include "portable/uart.h"
#include "sync.h"
#include "util/util.h"

struct fd_entry {
  tid_t owner_tid;
  enum fd_type type;
  const struct fd_ops* ops;
  fd_entry_flags flags;
  void* context;
};

static struct fd_entry global_fds[FD_NUM];
static mutex_t fd_table_mutex = MUTEX_INIT();

static int Is_Used_Fd(const struct fd_entry* ent) {
  return (ent->flags & FDFL_USED) != 0;
}

static size_t Uart_Read(void* context, void* buf, size_t len) {
  (void)context;
  static mutex_t uart_rx_mutex = MUTEX_INIT();
  if (buf == 0 || len == 0) return 0;

  Kernel_Mutex_Lock(&uart_rx_mutex);
  uint32_t result = pUART_Receive(UART_CHANNEL_USER, buf, len);
  Kernel_Mutex_Unlock(&uart_rx_mutex);
  return result;
}

static size_t Uart_Write(void* context, const void* buf, size_t len) {
  (void)context;
  return Uart_Queue_Write_Buffer(buf, len);
}

static size_t Uart_Write_Dir(void* context, const void* buf, size_t len) {
  (void)context;
  return Uart_Write_Direct(buf, len);
}

static size_t File_Read(void* context, void* buf, size_t len) {
  return FS_Read(context, buf, len);
}

static size_t File_Write(void* context, const void* buf, size_t len) {
  return FS_Write(context, buf, len);
}

static const struct fd_ops uart_que_ops = {
    .read = Uart_Read,
    .write = Uart_Write,
};

static const struct fd_ops uart_dir_ops = {
    .read = Uart_Read,
    .write = Uart_Write_Dir,
};

static const struct fd_ops file_ops = {
    .read = File_Read,
    .write = File_Write,
};

static size_t RM_GPIO_FD_Read(void* context, void* buf, size_t len) {
  if (buf == 0 || len != 1u) return (size_t)EOS_ERR_INVALID_ARGUMENT;

  int32_t level = pRM_GPIO_Read((rm_resource_id_t)(uintptr_t)context);
  if (level < 0) return (size_t)level;

  *(uint8_t*)buf = (uint8_t)level;
  return 1;
}

static size_t RM_GPIO_FD_Write(void* context, const void* buf, size_t len) {
  if (buf == 0 || len != 1u) return (size_t)EOS_ERR_INVALID_ARGUMENT;

  uint8_t level = *(const uint8_t*)buf;
  eos_err_code_t result =
      pRM_GPIO_Write((rm_resource_id_t)(uintptr_t)context, level);
  return result == EOS_ERR_OK ? 1u : (size_t)result;
}

static void RmGpio_Close(void* context) {
  Kernel_RM_Close_Resource((rm_resource_id_t)(uintptr_t)context);
}

static const struct fd_ops rm_gpio_ops = {
    .read = RM_GPIO_FD_Read,
    .write = RM_GPIO_FD_Write,
    .close = RmGpio_Close,
};

static const struct fd_ops* fd_type_ops[] = {
    [FD_TYPE_UART_QUEUE] = &uart_que_ops,
    [FD_TYPE_UART_DIRECT] = &uart_dir_ops,
    [FD_TYPE_FILE] = &file_ops,
    [FD_TYPE_RM_GPIO] = &rm_gpio_ops,
};

eos_err_code_t Init_Fd_Table(void) {
  kassert(FD_NUM > FD_STDERR &&
          "Not enough file descriptors to allocate standard streams.");

  global_fds[FD_STDIN] = (struct fd_entry){
      .type = FD_TYPE_UART_QUEUE,
      .ops = &uart_que_ops,
      .flags = FDFL_USED | FDFL_GLOBAL | FDFL_READABLE,
  };
  global_fds[FD_STDOUT] = (struct fd_entry){
      .type = FD_TYPE_UART_QUEUE,
      .ops = &uart_que_ops,
      .flags = FDFL_USED | FDFL_GLOBAL | FDFL_WRITABLE,
  };
  global_fds[FD_STDERR] = (struct fd_entry){
      .type = FD_TYPE_UART_DIRECT,
      .ops = &uart_dir_ops,
      .flags = FDFL_USED | FDFL_GLOBAL | FDFL_WRITABLE,
  };
  return EOS_ERR_OK;
}

int Alloc_Fd(enum fd_type type, fd_entry_flags flags, void* context) {
  task_t* task = Get_Current_Task();
  if (task == 0 || type <= FD_TYPE_INVALID || type >= BUFLEN(fd_type_ops) ||
      fd_type_ops[type] == 0)
    return -1;
  if (Kernel_Mutex_Lock(&fd_table_mutex) != S_SUCCESS) return -1;

  int fd = -1;
  for (uint32_t i = 0; i < FD_NUM; i++) {
    struct fd_entry* ent = &global_fds[i];
    if (!Is_Used_Fd(ent)) {
      ent->owner_tid = task->tid;
      ent->type = type;
      ent->ops = fd_type_ops[type];
      ent->flags = flags | FDFL_USED;
      ent->context = context;
      fd = (int)i;
      break;
    }
  }

  Kernel_Mutex_Unlock(&fd_table_mutex);
  return fd;
}

static struct fd_entry* Get_Fd(int fd, fd_entry_flags access) {
  task_t* task = Get_Current_Task();
  if (fd < 0 || fd >= FD_NUM || task == 0) return 0;
  if (Kernel_Mutex_Lock(&fd_table_mutex) != S_SUCCESS) return 0;

  const struct fd_entry* ent = &global_fds[fd];
  int valid = Is_Used_Fd(ent) && (ent->flags & access) == access &&
              ((ent->flags & FDFL_GLOBAL) || ent->owner_tid == task->tid) &&
              ent->ops != 0;
  struct fd_entry* result = valid ? &global_fds[fd] : 0;

  Kernel_Mutex_Unlock(&fd_table_mutex);
  return result;
}

size_t Read_Fd(int fd, void* buf, size_t len) {
  struct fd_entry* ent = Get_Fd(fd, FDFL_READABLE);
  if ((buf == 0 && len != 0) || ent == 0 || ent->ops->read == 0)
    return (size_t)EOS_ERR_BAD_FD;
  return ent->ops->read(ent->context, buf, len);
}

size_t Write_Fd(int fd, const void* buf, size_t len) {
  struct fd_entry* ent = Get_Fd(fd, FDFL_WRITABLE);
  if ((buf == 0 && len != 0) || ent == 0 || ent->ops->write == 0)
    return (size_t)EOS_ERR_BAD_FD;
  return ent->ops->write(ent->context, buf, len);
}

static eos_err_code_t Free_Fd(int fd) {
  task_t* task = Get_Current_Task();
  if (fd < 0 || fd >= FD_NUM || task == 0) return EOS_ERR_BAD_FD;
  if (Kernel_Mutex_Lock(&fd_table_mutex) != S_SUCCESS) return EOS_ERR_BUSY;

  struct fd_entry* ent = &global_fds[fd];
  const struct fd_ops* close_ops = 0;
  void* close_context = 0;
  eos_err_code_t result = EOS_ERR_BAD_FD;
  if (Is_Used_Fd(ent) &&
      (ent->owner_tid == task->tid || (ent->flags & FDFL_GLOBAL))) {
    close_ops = ent->ops;
    close_context = ent->context;
    *ent = (struct fd_entry){0};
    result = EOS_ERR_OK;
  }

  Kernel_Mutex_Unlock(&fd_table_mutex);
  if (result == EOS_ERR_OK && close_ops != 0 && close_ops->close != 0)
    close_ops->close(close_context);
  return result;
}

void Fd_Release_Task(tid_t tid) {
  if (tid == 0) return;
  sync_result_t lock_result = Kernel_Mutex_Lock(&fd_table_mutex);
  if (lock_result != S_SUCCESS && lock_result != S_DEADTASK) return;

  for (uint32_t i = 0; i < FD_NUM; i++) {
    struct fd_entry* ent = &global_fds[i];
    if (!Is_Used_Fd(ent) || (ent->flags & FDFL_GLOBAL) ||
        ent->owner_tid != tid) {
      continue;
    }
    if (ent->type == FD_TYPE_FILE && ent->context != 0)
      FS_Close((struct fs_file*)ent->context);
    if (ent->ops != 0 && ent->ops->close != 0) ent->ops->close(ent->context);
    *ent = (struct fd_entry){0};
  }

  Kernel_Mutex_Unlock(&fd_table_mutex);
}

void* Get_Context_Fd(int fd) {
  struct fd_entry* ent = Get_Fd(fd, 0);
  return ent == 0 ? 0 : ent->context;
}

eos_err_code_t Get_Fd_Context(int fd, enum fd_type type, fd_entry_flags access,
                              void** context) {
  if (context == 0) return EOS_ERR_INVALID_ARGUMENT;
  if (Get_Current_Task() == 0) return EOS_ERR_FAULT;

  struct fd_entry* ent = Get_Fd(fd, access);
  if (ent == 0 || ent->type != type) return EOS_ERR_BAD_HANDLE;

  *context = ent->context;
  return EOS_ERR_OK;
}

enum fd_type Get_Type_Fd(int fd) {
  struct fd_entry* ent = Get_Fd(fd, 0);
  return ent == 0 ? 0 : ent->type;
}

size_t Size_Fd(int fd) {
  struct fd_entry* ent = Get_Fd(fd, 0);
  if (ent->type != FD_TYPE_FILE) return EOS_ERR_INVALID_ARGUMENT;
  struct fs_file* file = ent->context;
  return FS_File_Size(file);
}

off_t Seek_Fd(int fd, off_t offset, enum seek_mode whence) {
  if (Get_Type_Fd(fd) != FD_TYPE_FILE) return EOS_ERR_TO_UINT32(EOS_ERR_BAD_FD);
  struct fs_file* file = Get_Context_Fd(fd);
  return FS_Seek(file, offset, whence);
}

eos_err_code_t Close_Fd(int fd) {
  struct fd_entry* fd_ent = Get_Fd(fd, 0);
  if (fd_ent->type == FD_TYPE_FILE) {
    struct fs_file* file = fd_ent->context;
    if (file == 0) return EOS_ERR_BAD_FD;
    int err = FS_Close(file);
    if (err != EOS_ERR_OK) return err;
  }
  eos_err_code_t err = Free_Fd(fd);
  return err;
}
