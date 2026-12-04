#include "fd.h"

#include <stdint.h>

#include "kernel/kassert.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "kernel/uart_queue.h"
#include "kernel_config.h"
#include "fs.h"
#include "portable/uart.h"
#include "sync.h"

#define BUFLEN(buf) (sizeof(buf) / sizeof(buf[0]))

struct fd_entry {
  uint32_t owner_tid;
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

static uint32_t Uart_Read(void* context, void* buf, size_t len) {
  (void)context;
  static mutex_t uart_rx_mutex = MUTEX_INIT();
  if (buf == 0 || len == 0) return 0;

  Kernel_Mutex_Lock(&uart_rx_mutex);
  uint32_t result = pUART_Receive(UART_CHANNEL_USER, buf, len, 0);
  Kernel_Mutex_Unlock(&uart_rx_mutex);
  return result;
}

static uint32_t Uart_Write(void* context, const void* buf, size_t len) {
  (void)context;
  return Uart_Queue_Write_Buffer(buf, len);
}

static uint32_t Uart_Write_Dir(void* context, const void* buf, size_t len) {
  (void)context;
  return Uart_Write_Direct(buf, len);
}

static uint32_t File_Read(void* context, void* buf, size_t len) {
  return (uint32_t)FS_Read(context, buf, len);
}

static uint32_t File_Write(void* context, const void* buf, size_t len) {
  return (uint32_t)FS_Write(context, buf, len);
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

static const struct fd_ops* fd_type_ops[] = {
    [FD_TYPE_UART_QUEUE] = &uart_que_ops,
    [FD_TYPE_UART_DIRECT] = &uart_dir_ops,
    [FD_TYPE_FILE] = &file_ops,
};

void Init_Fd_Table(void) {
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

uint32_t Read_Fd(int fd, void* buf, size_t len) {
  struct fd_entry* ent = Get_Fd(fd, FDFL_READABLE);
  if ((buf == 0 && len != 0) || ent == 0 || ent->ops->read == 0)
    return UINT32_MAX;
  return ent->ops->read(ent->context, buf, len);
}

uint32_t Write_Fd(int fd, const void* buf, size_t len) {
  struct fd_entry* ent = Get_Fd(fd, FDFL_WRITABLE);
  if ((buf == 0 && len != 0) || ent == 0 || ent->ops->write == 0)
    return UINT32_MAX;
  return ent->ops->write(ent->context, buf, len);
}

int Free_Fd(int fd) {
  task_t* task = Get_Current_Task();
  if (fd < 0 || fd >= FD_NUM || task == 0) return -1;
  if (Kernel_Mutex_Lock(&fd_table_mutex) != S_SUCCESS) return -1;

  struct fd_entry* ent = &global_fds[fd];
  int result = -1;
  if (Is_Used_Fd(ent) &&
      (ent->owner_tid == task->tid || (ent->flags & FDFL_GLOBAL))) {
    ent->flags = (ent->flags & ~FDFL_USED);
    result = 0;
  }

  Kernel_Mutex_Unlock(&fd_table_mutex);
  return result;
}

void* Get_Context_Fd(int fd) {
  struct fd_entry* ent = Get_Fd(fd, 0);
  return ent == 0 ? 0 : ent->context;
}

enum fd_type Get_Type_Fd(int fd) {
  struct fd_entry* ent = Get_Fd(fd, 0);
  return ent == 0 ? 0 : ent->type;
}
