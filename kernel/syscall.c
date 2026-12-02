#include "portable/syscall.h"

#include <stddef.h>
#include <stdint.h>

#include "fs.h"
#include "kassert.h"
#include "kernel/fd.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "sync.h"
#include "syscall_defs.h"
#include "task.h"

extern mutex_t tasks_mutex;
extern task_t tasks[NTASKS];

// Syscall for pJump_First_Task()
void Jump_First_Task(void) { pSystem_Call(SYSCALL_JUMP_FIRST_TASK); }

static void Syscall_Exit(void) {
  Task_Delete(Get_Current_Task());
  pPend_Task_Switch();
}

static uint32_t Syscall_Create(const char *name, void (*entry)(void *param),
                               void *param) {
  return Task_Create(name, entry, param, T_USER);
}

static uint32_t Syscall_Wakeup(uint32_t tid) {
  if (tid == 0) return 0;
  Kernel_Mutex_Lock(&tasks_mutex);
  task_t *task = Get_Task(tid);
  Kernel_Mutex_Lock(&task->task_mutex);
  if (task->state == T_WAITING) task->state = T_READY;
  Kernel_Mutex_Unlock(&task->task_mutex);
  Kernel_Mutex_Unlock(&tasks_mutex);
  return tid;
}

static void Syscall_Sleep(uint32_t ticks) {
  if (ticks == 0) return;
  Kernel_Mutex_Lock(&tasks_mutex);
  task_t *task = Get_Current_Task();
  Kernel_Mutex_Lock(&task->task_mutex);
  task->state = T_WAITING;
  task->wakeup_time = pGet_Tick() + ticks;
  Kernel_Mutex_Unlock(&task->task_mutex);
  Kernel_Mutex_Unlock(&tasks_mutex);
  pPend_Task_Switch();
}
/*
void Pause() {
  task_t *task = Get_Current_Task();
  mutex_lock(&task->task_mutex);
  task->state =
  mutex_unlock(&task->task_mutex);
  Yield();
}
*/

static uint32_t Syscall_Wait(uint32_t tid) {
  if (tid == 0) return WAIT_RESULT_INVALID;

  Kernel_Mutex_Lock(&tasks_mutex);
  uint32_t result = WAIT_RESULT_INVALID;
  for (uint32_t i = 0; i < NTASKS; i++) {
    if (tasks[i].tid == tid) {
      if (tasks[i].state == T_UNUSED) {
        result = WAIT_RESULT_COMPLETE;
      } else {
        result = WAIT_RESULT_PENDING;
        pPend_Task_Switch();
      }
      break;
    }
  }
  Kernel_Mutex_Unlock(&tasks_mutex);
  return result;
}

static uint32_t Syscall_Read(int fd, void *buf, size_t len) {
  return Read_Fd(fd, buf, len);
}

static uint32_t Syscall_Get_Tid() {
  uint32_t irq_state = pIRQ_Save();
  uint32_t tid = Get_Current_Task()->tid;
  pIRQ_Restore(irq_state);
  return tid;
}

static uint32_t Syscall_Write(int fd, const void *buf, size_t len) {
  return Write_Fd(fd, buf, len);
}

static uint32_t Syscall_Open(const char *path, int flags) {
  struct fs_file *file = FS_Open(path, flags);
  if (file == 0) return (uint32_t)-1;
  fd_entry_flags fd_flags = 0;
  if (flags & FS_O_WRITE) fd_flags |= FDFL_WRITABLE;
  if ((flags & FS_O_READ) == FS_O_READ) fd_flags |= FDFL_READABLE;
  int fd = Alloc_Fd(FD_TYPE_FILE, fd_flags, file);
  if (fd < 0) {
    FS_Close(file);
    return (uint32_t)-1;
  }
  return (uint32_t)fd;
}

static uint32_t Syscall_Close(int fd) {
  if (Get_Type_Fd(fd) == FD_TYPE_FILE) {
    struct fs_file *file = Get_Context_Fd(fd);
    if (file == 0) return (uint32_t)-1;
    int err = FS_Close(file);
    if (err != 0) return (uint32_t)err;
  }
  return (uint32_t)Free_Fd(fd);
}

static off_t Syscall_Seek(int fd, off_t offset, enum seek_mode whence) {
  if (Get_Type_Fd(fd) != FD_TYPE_FILE) return -1;
  struct fs_file *file = Get_Context_Fd(fd);
  return FS_Seek(file, offset, whence);
}

void Syscall_Handler(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                     uint32_t arg2, uint32_t arg3, uint32_t *ret) {
  (void)arg3;
  switch (sysnum) {
    case SYSCALL_JUMP_FIRST_TASK:
      pSet_Current_Task_Privilege();
      pJump_First_Task();
      break;
    case SYSCALL_YIELD:
      pPend_Task_Switch();
      break;
    case SYSCALL_EXIT:
      Syscall_Exit();
      break;
    case SYSCALL_CREATE:
      *ret = (uint32_t)Syscall_Create((const char *)arg0,
                                      (void (*)(void *))arg1, (void *)arg2);
      break;
    case SYSCALL_SLEEP:
      Syscall_Sleep(arg0);
      break;
    case SYSCALL_WAKEUP:
      *ret = (uint32_t)Syscall_Wakeup(arg0);
      break;
    case SYSCALL_MUTEX_LOCK:
      *ret = (uint32_t)Kernel_Mutex_Lock((mutex_t *)arg0);
      break;
    case SYSCALL_MUTEX_UNLOCK:
      *ret = (uint32_t)Kernel_Mutex_Unlock((mutex_t *)arg0);
      break;
    case SYSCALL_MUTEX_TRY_LOCK:
      *ret = (uint32_t)Kernel_Mutex_Try_Lock((mutex_t *)arg0);
      break;
    case SYSCALL_PRINT_TASKS:
      Kernel_Print_Tasks();
      break;
    case SYSCALL_READ:
      *ret = Syscall_Read((int)arg0, (void *)arg1, (size_t)arg2);
      break;
    case SYSCALL_WAIT:
      *ret = Syscall_Wait((uint32_t)arg0);
      break;
    case SYSCALL_SEMAPHORE_WAIT:
      *ret = (uint32_t)Kernel_Semaphore_Wait((semaphore_t *)arg0);
      break;
    case SYSCALL_SEMAPHORE_SIGNAL:
      *ret = (uint32_t)Kernel_Semaphore_Signal((semaphore_t *)arg0);
      break;
    case SYSCALL_GET_TICK:
      *ret = pGet_Tick();
      break;
    case SYSCALL_GET_TID:
      *ret = Syscall_Get_Tid();
      break;
    case SYSCALL_WRITE:
      *ret = Syscall_Write((int)arg0, (const void *)arg1, (size_t)arg2);
      break;
    case SYSCALL_OPEN:
      *ret = Syscall_Open((const char *)arg0, (int)arg1);
      break;
    case SYSCALL_CLOSE:
      *ret = Syscall_Close((int)arg0);
      break;
    case SYSCALL_SEEK:
      *ret = (uint32_t)Syscall_Seek((int)arg0, (off_t)arg1,
                                    (enum seek_mode)arg2);
      break;
    default:
      Panic("Undefined syscall number");
  }
}