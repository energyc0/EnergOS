#include "fd.h"
#include "kernel/task.h"
#include "kernel/typedefs.h"
#include "kernel_config.h"
#include "string.h"
#include "sync.h"
#include "user/syscall.h"

struct fd_entry {
  uint32_t owner_tid;
  enum fd_type type;
  struct fd_ops* ops;
  enum fd_entry_flags flags;
  void* context;
  mutex_t lock;
};

struct fd_entry global_fds[FD_NUM];

static int Is_Used_Fd(struct fd_entry* ent) {
  return (ent->flags & FDFL_USED) > 0;
}

// Return valid fd for the given index or return NULL.
static struct fd_entry* Get_Used_Fd(int fd) {
  if (fd >= 0 && fd < FD_NUM && Is_Used_Fd(&global_fds[fd])) {
    return &global_fds[fd];
  }
  return 0;
}

int Alloc_Fd(enum fd_type type, enum fd_entry_flags flags, struct fd_ops* ops,
             void* context) {
  for (uint32_t i = 0; i < FD_NUM; i++) {
    if (!Is_Used_Fd(&global_fds[i])) {
      struct fd_entry* ent = &global_fds[i];
      ent->owner_tid = Get_Current_Task()->tid;
      ent->type = type;
      ent->flags = flags;
      ent->ops = ops;
      ent->context = context;
      memset(&ent->lock, 0, sizeof(ent->lock));
      return i;
    }
  }
  return -1;
}

int Free_Fd(int fd) {
  struct fd_entry* ent = Get_Used_Fd(fd);
  if (ent) {
    ent->flags = (ent->flags & ~FDFL_USED);
    return 0;
  }
  return -1;
}

uint32_t Read_Fd(int fd, void* buf, uint32_t len) {
  struct fd_entry* ent = Get_Used_Fd(fd);
  if (!ent || (ent->flags & FDFL_READABLE) == 0) return -1;
  if ((ent->flags & FDFL_GLOBAL) || ent->owner_tid == Get_Current_Task()->tid) {
    return ent->ops->read(ent->context, buf, len);
  }
  return -1;
}

uint32_t Write_Fd(int fd, void* buf, uint32_t len) {
  struct fd_entry* ent = Get_Used_Fd(fd);
  if (!ent || (ent->flags & FDFL_WRITABLE) == 0) return -1;
  if ((ent->flags & FDFL_GLOBAL) || ent->owner_tid == Get_Current_Task()->tid) {
    return ent->ops->write(ent->context, buf, len);
  }
  return -1;
}