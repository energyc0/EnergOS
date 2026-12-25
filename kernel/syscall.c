#include "portable/syscall.h"

#include <stddef.h>
#include <stdint.h>

#include "fs.h"
#include "kernel/fd.h"
#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/kernel_config.h"
#include "portable/scheduler.h"
#include "portable/time.h"
#include "user/syscall.h"
#include "util/string.h"
#include "sync.h"
#include "syscall_defs.h"
#include "task.h"
#include "resource_manager.h"

extern mutex_t tasks_mutex;
extern uint8_t __user_ram_start;
extern uint8_t __user_ram_end;
extern uint8_t __user_text_start;
extern uint8_t __user_text_end;

static int Copy_User_String(char *dst, size_t dst_size, const char *src);

static int Is_User_Range(const void *buf, size_t len, uintptr_t region_start,
                         uintptr_t region_end) {
  if (len == 0) return 1;

  uintptr_t start = (uintptr_t)buf;
  return start >= region_start && start < region_end &&
         len <= region_end - start;
}

static int Ranges_Overlap(const void *first, size_t first_size,
                          const void *second, size_t second_size) {
  uintptr_t first_start = (uintptr_t)first;
  uintptr_t second_start = (uintptr_t)second;
  if (first_start <= second_start)
    return second_start - first_start < first_size;
  return first_start - second_start < second_size;
}

static int Is_User_Writable_Buffer(const void *buf, size_t len) {
  uintptr_t user_start = (uintptr_t)&__user_ram_start;
  uintptr_t user_end = (uintptr_t)&__user_ram_end;
  return Is_User_Range(buf, len, user_start, user_end);
}

static int Is_Aligned(const void *buf, size_t alignment) {
  return (uintptr_t)buf % alignment == 0;
}

static int Is_User_Readable_Buffer(const void *buf, size_t len) {
  uintptr_t user_ram_start = (uintptr_t)&__user_ram_start;
  uintptr_t user_ram_end = (uintptr_t)&__user_ram_end;
  uintptr_t user_text_start = (uintptr_t)&__user_text_start;
  uintptr_t user_text_end = (uintptr_t)&__user_text_end;
  return Is_User_Range(buf, len, user_ram_start, user_ram_end) ||
         Is_User_Range(buf, len, user_text_start, user_text_end);
}

// Syscall for pJump_Task()
void Jump_Task(void) { pSystem_Call(SYSCALL_JUMP_TASK); }

static tid_t Syscall_Create(const char *name, void (*entry)(void *param),
                            void *param) {
  // Validates arguments and copies name to buffer
  return Task_Create(name, entry, param, T_USER);
}

static void Syscall_Execute(const char *name, void (*entry)(void *),
                            void *param, uint32_t options) {
  enum task_privilege privilege = options & EXECUTE_PRIVILEGE_MASK;
  uint32_t flags = options >> EXECUTE_FLAGS_SHIFT;

  if (privilege != T_USER && privilege != T_KERNEL) return;
  if (flags & ~EXECUTE_FLAG_MASK) return;

  task_t *task = Get_Current_Task();
  if (!task || task->state != T_RUNNING) return;
  if (task->privilege == T_USER && privilege == T_KERNEL) return;
  if (!(flags & EXECUTE_FLAG_REPLACE)) return;
  if (!pTask_Entry_Is_Valid(entry)) return;

  char task_name[TASK_NAME_MAX_SIZE];
  if (task->privilege == T_KERNEL) {
    if (!name) return;

    size_t len = strnlen(name, sizeof(task_name));
    if (len >= sizeof(task_name)) return;

    strlcpy(task_name, name, len + 1);
  } else {
    if (!Copy_User_String(task_name, sizeof(task_name), name)) return;
  }

  Task_Replace(task_name, entry, param, privilege);
}

static int32_t Syscall_Execute_File(const char *filename, user_slot_t slot,
                                    enum execute_flag_bits_t flags) {
  (void)filename;
  (void)slot;
  (void)flags;
  // TODO: Submit the ENX request before blocking the caller.
  return EOS_ERR_ERROR;
}

static uint32_t Syscall_Wakeup(tid_t tid) {
  if (tid == 0) return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  Kernel_Mutex_Lock(&tasks_mutex);
  task_t *task = Get_Task(tid);
  if (task == 0) {
    Kernel_Mutex_Unlock(&tasks_mutex);
    return EOS_ERR_TO_UINT32(EOS_ERR_NO_ENTRY);
  }
  critical_state_t state = Enter_Critical();
  if (task->state == T_WAITING) task->state = T_READY;
  Exit_Critical(state);
  Kernel_Mutex_Unlock(&tasks_mutex);
  return tid;
}

static void Syscall_Sleep(uint32_t ticks) { Kernel_Task_Sleep(ticks); }

static uint32_t Syscall_Wait(tid_t tid) {
  if (tid == 0) return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);

  Kernel_Mutex_Lock(&tasks_mutex);
  uint32_t result = WAIT_RESULT_INVALID;
  task_t *task = Get_Task(tid);
  if (task) {
    critical_state_t critical_state = Enter_Critical();
    enum task_state state = task->state;
    Exit_Critical(critical_state);
    if (state == T_UNUSED) {
      result = WAIT_RESULT_COMPLETE;
    } else {
      result = WAIT_RESULT_PENDING;
      pPend_Task_Switch();
    }
  }
  Kernel_Mutex_Unlock(&tasks_mutex);
  return result;
}

static uint32_t Syscall_Read(int fd, void *buf, size_t len) {
  if (!Is_User_Writable_Buffer(buf, len))
    return EOS_ERR_TO_UINT32(EOS_ERR_FAULT);
  return Read_Fd(fd, buf, len);
}

static tid_t Syscall_Get_Tid() {
  critical_state_t state = Enter_Critical();
  tid_t tid = Get_Current_Tid();
  Exit_Critical(state);
  return tid;
}

static uint32_t Syscall_Write(int fd, const void *buf, size_t len) {
  if (!Is_User_Readable_Buffer(buf, len))
    return EOS_ERR_TO_UINT32(EOS_ERR_FAULT);
  return Write_Fd(fd, buf, len);
}

// TODO: Validate the source string against the current task's MPU regions.
static int Copy_User_String(char *dst, size_t dst_size, const char *src) {
  if (dst == 0 || src == 0 || dst_size == 0) return 0;

  uintptr_t start = (uintptr_t)src;
  for (size_t i = 0; i < dst_size; i++) {
    if (i > UINTPTR_MAX - start) return 0;

    const void *address = (const void *)(start + i);
    if (!Is_User_Readable_Buffer(address, 1)) return 0;

    dst[i] = *(const char *)address;
    if (dst[i] == '\0') return 1;
  }

  return 0;
}

static uint32_t Syscall_Open(const char *path, int flags) {
  if (path == 0) return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  char path_buf[SYSCALL_MAX_STRING_SIZE];
  if (!Is_User_Readable_Buffer(path, sizeof(path_buf))) {
    if (!Copy_User_String(path_buf, sizeof(path_buf), path))
      return EOS_ERR_TO_UINT32(EOS_ERR_FAULT);
  } else {
    size_t len = strnlen(path, SYSCALL_MAX_STRING_SIZE);
    // Cannot proccess very long string
    if (len >= SYSCALL_MAX_STRING_SIZE)
      return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
    strlcpy(path_buf, path, len + 1);
  }

  struct fs_file *file = FS_Open(path_buf, flags);
  if (file == 0) return EOS_ERR_TO_UINT32(EOS_ERR_NO_ENTRY);

  fd_entry_flags fd_flags = 0;
  if (flags & FS_O_WRITE) fd_flags |= FDFL_WRITABLE;
  if ((flags & FS_O_READ) == FS_O_READ) fd_flags |= FDFL_READABLE;

  int fd = Alloc_Fd(FD_TYPE_FILE, fd_flags, file);
  if (fd < 0) {
    FS_Close(file);
    return EOS_ERR_TO_UINT32(EOS_ERR_NO_MEM);
  }

  return (uint32_t)fd;
}

static uint32_t Syscall_Close(int fd) { return Close_Fd(fd); }

static uint32_t Syscall_Seek(int fd, off_t offset, enum seek_mode whence) {
  return Seek_Fd(fd, offset, whence);
}

static uint32_t Syscall_Mutex_Lock(mutex_t *mtx) {
  if (!Is_User_Writable_Buffer(mtx, sizeof(mutex_t)) ||
      !Is_Aligned(mtx, _Alignof(mutex_t)))
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  eos_err_code_t err = Kernel_Mutex_Lock(mtx);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Mutex_Unlock(mutex_t *mtx) {
  if (!Is_User_Writable_Buffer(mtx, sizeof(mutex_t)) ||
      !Is_Aligned(mtx, _Alignof(mutex_t)))
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  eos_err_code_t err = Kernel_Mutex_Unlock(mtx);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Mutex_Try_Lock(mutex_t *mtx) {
  if (!Is_User_Writable_Buffer(mtx, sizeof(mutex_t)) ||
      !Is_Aligned(mtx, _Alignof(mutex_t)))
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  eos_err_code_t err = Kernel_Mutex_Try_Lock(mtx);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Semaphore_Give(semaphore_counter_t *sem) {
  if (!Is_User_Writable_Buffer(sem, sizeof(semaphore_counter_t)))
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  eos_err_code_t err = Kernel_Semaphore_Counter_Give(sem);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Semaphore_Take(semaphore_counter_t *sem) {
  if (!Is_User_Writable_Buffer(sem, sizeof(semaphore_counter_t)))
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  eos_err_code_t err = Kernel_Semaphore_Counter_Take(sem);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Event_Wait(event_t *evt, event_wait_bits_t mask,
                                   event_flag_bits_t wait_flags) {
  if (!Is_User_Writable_Buffer(evt, sizeof(event_t)) ||
      !Is_Aligned(evt, _Alignof(event_t))) {
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  }
  eos_err_code_t err = Kernel_Event_Wait(evt, mask, wait_flags);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Event_Signal(event_t *evt, event_wait_bits_t mask,
                                     event_signal_flag_bits_t signal_flags) {
  if (!Is_User_Writable_Buffer(evt, sizeof(event_t)) ||
      !Is_Aligned(evt, _Alignof(event_t))) {
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  }
  eos_err_code_t err = Kernel_Event_Signal(evt, mask, signal_flags);
  return EOS_ERR_TO_UINT32(err);
}

static uint32_t Syscall_Event_Clear_Bits(event_t *evt, event_wait_bits_t mask,
                                         event_wait_bits_t *previous_mask) {
  if (!Is_User_Writable_Buffer(evt, sizeof(event_t)) ||
      !Is_Aligned(evt, _Alignof(event_t))) {
    return EOS_ERR_TO_UINT32(EOS_ERR_INVALID_ARGUMENT);
  }
  if (previous_mask) {
    if (!Is_User_Writable_Buffer(previous_mask, sizeof(*previous_mask)) ||
        !Is_Aligned(previous_mask, _Alignof(event_wait_bits_t)) ||
        Ranges_Overlap(evt, sizeof(*evt), previous_mask,
                       sizeof(*previous_mask))) {
      return S_INVALID_ARGUMENT;
    }
    *previous_mask = Kernel_Event_Clear_Bits(evt, mask);
  } else {
    Kernel_Event_Clear_Bits(evt, mask);
  }
  return S_SUCCESS;
}

void Syscall_Handler(uint32_t sysnum, uint32_t arg0, uint32_t arg1,
                     uint32_t arg2, uint32_t arg3, uint32_t *ret) {
  (void)arg3;
  switch (sysnum) {
    case SYSCALL_JUMP_TASK:
      pSet_Current_Task_Context();
      pJump_Task();
      break;
    case SYSCALL_YIELD:
      pPend_Task_Switch();
      break;
    case SYSCALL_EXIT:
      Kernel_Exit();
      break;
    case SYSCALL_CREATE:
      *ret = (uint32_t)Syscall_Create((const char *)arg0,
                                      (void (*)(void *))arg1, (void *)arg2);
      break;
    case SYSCALL_EXECUTE:
      Syscall_Execute((const char *)arg0, (void (*)(void *))arg1, (void *)arg2,
                      arg3);
      break;
    case SYSCALL_EXECUTE_FILE:
      *ret =
          (uint32_t)Syscall_Execute_File((const char *)arg0, (user_slot_t)arg1,
                                         (enum execute_flag_bits_t)arg2);
      break;
    case SYSCALL_SLEEP:
      Syscall_Sleep(arg0);
      break;
    case SYSCALL_WAKEUP:
      *ret = (uint32_t)Syscall_Wakeup(arg0);
      break;
    case SYSCALL_MUTEX_LOCK:
      *ret = Syscall_Mutex_Lock((mutex_t *)arg0);
      break;
    case SYSCALL_MUTEX_UNLOCK:
      *ret = Syscall_Mutex_Unlock((mutex_t *)arg0);
      break;
    case SYSCALL_MUTEX_TRY_LOCK:
      *ret = Syscall_Mutex_Try_Lock((mutex_t *)arg0);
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
    case SYSCALL_SEMAPHORE_TAKE:
      *ret = Syscall_Semaphore_Take((semaphore_counter_t *)arg0);
      break;
    case SYSCALL_SEMAPHORE_GIVE:
      *ret = Syscall_Semaphore_Give((semaphore_counter_t *)arg0);
      break;
    case SYSCALL_EVENT_WAIT:
      *ret = Syscall_Event_Wait((event_t *)arg0, arg1, arg2);
      break;
    case SYSCALL_EVENT_SIGNAL:
      *ret = Syscall_Event_Signal((event_t *)arg0, arg1, arg2);
      break;
    case SYSCALL_EVENT_CLEAR_BITS:
      *ret = Syscall_Event_Clear_Bits((event_t *)arg0, arg1,
                                      (event_wait_bits_t *)arg2);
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
      *ret =
          (uint32_t)Syscall_Seek((int)arg0, (off_t)arg1, (enum seek_mode)arg2);
      break;
    case SYSCALL_RM_ACQUIRE:
      *ret = (uint32_t)Kernel_RM_Acquire((rm_resource_id_t)arg0, arg1);
      break;
    case SYSCALL_RM_RELEASE:
      *ret = (uint32_t)Kernel_RM_Release((rm_handle_t)arg0);
      break;
    case SYSCALL_RM_GPIO_CONFIGURE:
      *ret = (uint32_t)Kernel_RM_GPIO_Configure(
          (rm_handle_t)arg0, (rm_gpio_mode_t)arg1, (rm_gpio_pull_t)arg2,
          (rm_gpio_speed_t)arg3);
      break;
    default:
      *ret = EOS_ERR_TO_UINT32(EOS_ERR_ERROR);
      break;
  }
}