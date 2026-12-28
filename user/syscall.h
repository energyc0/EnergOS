#ifndef SYSCALL_H
#define SYSCALL_H

#include <stddef.h>
#include <stdint.h>
#include "user/typedefs.h"

// Return execution to another task.
void Yield(void);

// Terminate the current task.
void Exit(void);

// Create an unprivileged user task with the given name and entry point.
// Returns the task ID of the new task.
// param is passed unchanged; its storage must remain valid while the task uses
// it.
tid_t Create(const char *name, task_entry_t entry, void *param);

// Release held synchronization primitives before requesting replacement.
// A successful replacement keeps the caller's TID and does not return.
// Execute returns only on failure.
void Execute(const char *name, task_entry_t entry, void *param,
             enum task_privilege privilege);

// Load an ENX image without starting it. On success, pass *entry to Execute.
// On failure, return a negative error and leave *entry
// unchanged.
eos_err_code_t Load_Task(const char *filename, user_slot_t slot,
                         task_entry_t *entry);

void Print_Task_List(void);

// Pause execution of the current task for a specified number of ticks.
void Sleep(uint32_t ticks);

// Pause execution until scheduler won't wake the task up.
// void Pause();

// Try to wakeup the task from sleeping state.
uint32_t Wakeup(tid_t tid);

// Wait for the task identified by tid to finish cleanup.
// Replacing the task preserves its TID and does not wake callers.
//
// EOS_ERR_OK               The task finished, or its unused slot still
//                          holds the requested TID.
// EOS_ERR_NO_ENTRY         No slot holds this TID, including after reuse.
// EOS_ERR_INVALID_ARGUMENT The TID is zero or belongs to the caller.
// EOS_ERR_BUSY             Waiting would create a cycle of task waits.
//
// Applications using the former TID return value must be rebuilt.
eos_err_code_t Wait(tid_t tid);

// Read up to len bytes from fd into buf; returns the count read.
size_t Read(int fd, void *buf, size_t len);

// Write up to len bytes from buf to fd; returns the count written.
size_t Write(int fd, const void *buf, size_t len);

// Close the given file descriptor.
// Return 0 on success, negative value on failure.
eos_err_code_t Close(int fd);

// Open the given file with the given flags.
// Return file descriptor on success, negative value on failure.
int32_t Open(const char *path, fs_open_flags flags);

// Change the position of the file
//
// The change in position is determined by the offset and whence flag.
// Returns the new position of the file, or a negative error code on failure.
off_t Seek(int fd, off_t offset, enum seek_mode whence);

// Use system call to use HAL functions.
uint32_t Get_Tick();

// Use system call to access kernel task structure
tid_t Get_Tid();

#endif
