#include "syscall.h"

#include "user/syscall_defs.h"
#include "user/syscall_internal.h"

void Yield(void) { pSystem_Call(SYSCALL_YIELD); }

void Exit(void) { pSystem_Call(SYSCALL_EXIT); }

tid_t Create(const char* name, void (*entry)(void* param), void* param) {
  return pSystem_Call_Arg3(SYSCALL_CREATE, (uint32_t)name, (uint32_t)entry,
                           (uint32_t)param);
}

void Execute(const char* name, void (*entry)(void* param), void* param,
             enum task_privilege privilege,
             enum execute_flag_bits_t flag_bits) {
  if (privilege != T_USER && privilege != T_KERNEL) return;
  if ((uint32_t)flag_bits & ~EXECUTE_FLAG_MASK) return;

  uint32_t options =
      ((uint32_t)flag_bits << EXECUTE_FLAGS_SHIFT) | (uint32_t)privilege;

  pSystem_Call_Arg4(SYSCALL_EXECUTE, (uint32_t)name, (uint32_t)entry,
                    (uint32_t)param, options);
}

int32_t Execute_File(const char* filename, user_slot_t slot,
                     enum execute_flag_bits_t flag_bits) {
  return (int32_t)pSystem_Call_Arg3(SYSCALL_EXECUTE_FILE, (uint32_t)filename,
                                    (uint32_t)slot, (uint32_t)flag_bits);
}

void Print_Task_List(void) { pSystem_Call(SYSCALL_PRINT_TASKS); }

void Sleep(uint32_t ticks) { pSystem_Call_Arg1(SYSCALL_SLEEP, ticks); }

tid_t Wait(tid_t tid) {
  for (;;) {
    uint32_t result = pSystem_Call_Arg1(SYSCALL_WAIT, tid);
    if (result == WAIT_RESULT_COMPLETE) return tid;
    if (result == WAIT_RESULT_INVALID) return 0;
    // If WAIT_RESULT_PENDING then try again
  }
}

size_t Read(int fd, void* buf, size_t len) {
  return (size_t)pSystem_Call_Arg3(SYSCALL_READ, (uint32_t)fd, (uint32_t)buf,
                                   (uint32_t)len);
}

size_t Write(int fd, const void* buf, size_t len) {
  return (size_t)pSystem_Call_Arg3(SYSCALL_WRITE, (uint32_t)fd, (uint32_t)buf,
                                   (uint32_t)len);
}

uint32_t Wakeup(tid_t tid) { return pSystem_Call_Arg1(SYSCALL_WAKEUP, tid); }

off_t Seek(int fd, off_t offset, enum seek_mode whence) {
  return (off_t)pSystem_Call_Arg3(SYSCALL_SEEK, (uint32_t)fd, (uint32_t)offset,
                                  (uint32_t)whence);
}

int32_t Open(const char* path, fs_open_flags flags) {
  return (int32_t)pSystem_Call_Arg2(SYSCALL_OPEN, (uint32_t)path,
                                    (uint32_t)flags);
}

eos_err_code_t Close(int fd) {
  uint32_t result = pSystem_Call_Arg1(SYSCALL_CLOSE, (uint32_t)fd);
  return (eos_err_code_t)(int32_t)result;
}

uint32_t Get_Tick() { return pSystem_Call(SYSCALL_GET_TICK); }

tid_t Get_Tid() { return pSystem_Call(SYSCALL_GET_TID); }