#include "syscall.h"

#include "user/syscall_defs.h"
#include "user/syscall_internal.h"
#include "user/typedefs.h"

void Yield(void) { pSystem_Call(SYSCALL_YIELD); }

void Exit(void) { pSystem_Call(SYSCALL_EXIT); }

tid_t Create(const char* name, task_entry_t entry, void* param) {
  return pSystem_Call_Arg3(SYSCALL_CREATE, (uintptr_t)name, (uintptr_t)entry,
                           (uintptr_t)param);
}

void Execute(const char* name, task_entry_t entry, void* param,
             enum task_privilege privilege) {
  if (privilege != T_USER && privilege != T_KERNEL) return;

  pSystem_Call_Arg4(SYSCALL_EXECUTE, (uintptr_t)name, (uintptr_t)entry,
                    (uintptr_t)param, (uint32_t)privilege);
}

eos_err_code_t Load_Task(const char* filename, user_slot_t slot,
                         task_entry_t* entry) {
  if (!entry || !filename) return EOS_ERR_INVALID_ARGUMENT;

  enx_result_t result = {.error = EOS_ERR_ERROR};

  eos_err_code_t err = pSystem_Call_Arg3(SYSCALL_LOAD_TASK, (uintptr_t)filename,
                                         (uint32_t)slot, (uintptr_t)&result);

  if (err == EOS_ERR_OK) err = result.error;
  if (err == EOS_ERR_OK) *entry = result.entry;
  return err;
}

void Print_Task_List(void) { pSystem_Call(SYSCALL_PRINT_TASKS); }

void Sleep(uint32_t ticks) { pSystem_Call_Arg1(SYSCALL_SLEEP, ticks); }

eos_err_code_t Wait(tid_t tid) {
  return (eos_err_code_t)pSystem_Call_Arg1(SYSCALL_WAIT, tid);
}

size_t Read(int fd, void* buf, size_t len) {
  return (size_t)pSystem_Call_Arg3(SYSCALL_READ, (uint32_t)fd, (uintptr_t)buf,
                                   (uint32_t)len);
}

size_t Write(int fd, const void* buf, size_t len) {
  return (size_t)pSystem_Call_Arg3(SYSCALL_WRITE, (uint32_t)fd, (uintptr_t)buf,
                                   (uint32_t)len);
}

uint32_t Wakeup(tid_t tid) { return pSystem_Call_Arg1(SYSCALL_WAKEUP, tid); }

off_t Seek(int fd, off_t offset, enum seek_mode whence) {
  return (off_t)pSystem_Call_Arg3(SYSCALL_SEEK, (uint32_t)fd, (uint32_t)offset,
                                  (uint32_t)whence);
}

int32_t Open(const char* path, fs_open_flags flags) {
  return (int32_t)pSystem_Call_Arg2(SYSCALL_OPEN, (uintptr_t)path,
                                    (uint32_t)flags);
}

eos_err_code_t Close(int fd) {
  uint32_t result = pSystem_Call_Arg1(SYSCALL_CLOSE, (uint32_t)fd);
  return (eos_err_code_t)(int32_t)result;
}

uint32_t Get_Tick() { return pSystem_Call(SYSCALL_GET_TICK); }

tid_t Get_Tid() { return pSystem_Call(SYSCALL_GET_TID); }
