#include "kernel/fd.h"

#include <stdint.h>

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

static inline int Lock_Fd_Table(void) {
  sync_result_t result = Kernel_Mutex_Lock(&fd_table_mutex);
  return result == S_SUCCESS || result == S_DEADTASK;
}

static inline void Unlock_Fd_Table(void) {
  Kernel_Mutex_Unlock(&fd_table_mutex);
}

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

static eos_err_code_t File_Close(void* context) {
  return context ? FS_Close(context) : EOS_ERR_BAD_FD;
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
    .read = File_Read, .write = File_Write, .close = File_Close};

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

static eos_err_code_t RmGpio_Close(void* context) {
  Kernel_RM_Close_Resource((rm_resource_id_t)(uintptr_t)context);
  return EOS_ERR_OK;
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
  if (!Lock_Fd_Table()) return -1;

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

  Unlock_Fd_Table();
  return fd;
}

static struct fd_entry* Get_Fd(int fd, fd_entry_flags access) {
  task_t* task = Get_Current_Task();
  if (fd < 0 || fd >= FD_NUM || task == 0) return 0;
  if (!Lock_Fd_Table()) return 0;

  const struct fd_entry* ent = &global_fds[fd];
  int valid = Is_Used_Fd(ent) && (ent->flags & access) == access &&
              ((ent->flags & FDFL_GLOBAL) || ent->owner_tid == task->tid) &&
              ent->ops != 0;
  struct fd_entry* result = valid ? &global_fds[fd] : 0;

  Unlock_Fd_Table();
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

// Detach under the table lock. Run potentially slow I/O after unlocking.
struct pending_close {
  const struct fd_ops* ops;
  void* context;
};

static struct pending_close Detach_Fd(struct fd_entry* ent) {
  struct pending_close pending = {ent->ops, ent->context};
  *ent = (struct fd_entry){0};
  return pending;
}

static eos_err_code_t Finish_Close(struct pending_close pending) {
  if (!pending.ops) return EOS_ERR_BAD_FD;
  if (!pending.ops->close) return EOS_ERR_OK;  // Shared UART channel.
  return pending.ops->close(pending.context);
}

eos_err_code_t Close_Fd(int fd) {
  task_t* task = Get_Current_Task();
  if (fd < 0 || fd >= FD_NUM || !task) return EOS_ERR_BAD_FD;
  if (!Lock_Fd_Table()) return EOS_ERR_BUSY;

  struct fd_entry* ent = &global_fds[fd];
  if (!Is_Used_Fd(ent) ||
      (!(ent->flags & FDFL_GLOBAL) && ent->owner_tid != task->tid)) {
    Unlock_Fd_Table();
    return EOS_ERR_BAD_FD;
  }

  struct pending_close pending = Detach_Fd(ent);
  Unlock_Fd_Table();
  return Finish_Close(pending);
}

void Fd_Release_Task(tid_t tid) {
  if (!tid || !Lock_Fd_Table()) return;

  struct pending_close pending[FD_NUM];
  size_t count = 0;
  for (uint32_t i = 0; i < FD_NUM; i++) {
    struct fd_entry* ent = &global_fds[i];
    if (Is_Used_Fd(ent) && !(ent->flags & FDFL_GLOBAL) && ent->owner_tid == tid)
      pending[count++] = Detach_Fd(ent);
  }
  Unlock_Fd_Table();

  for (size_t i = 0; i < count; i++) (void)Finish_Close(pending[i]);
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

int Open_Fd(const char* filename, fs_open_flags flags) {
  struct fs_file* file = FS_Open(filename, flags);
  if (file == 0) return EOS_ERR_TO_UINT32(EOS_ERR_NO_ENTRY);

  fd_entry_flags fd_flags = 0;
  if (flags & FS_O_WRITE) fd_flags |= FDFL_WRITABLE;
  if ((flags & FS_O_READ) == FS_O_READ) fd_flags |= FDFL_READABLE;

  int fd = Alloc_Fd(FD_TYPE_FILE, fd_flags, file);
  if (fd < 0) {
    FS_Close(file);
    return EOS_ERR_TO_UINT32(EOS_ERR_NO_MEM);
  }

  return fd;
}
