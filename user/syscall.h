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
tid_t Create(const char *name, void (*entry)(void *param), void *param);

// Release held synchronization primitives before requesting replacement.
// A successful replacement keeps the caller's TID and does not return.
// Execute returns only on failure.
void Execute(const char *name, void (*entry)(void *param), void *param,
             enum task_privilege privilege, enum execute_flag_bits_t flag_bits);
int32_t Execute_File(const char *filename, user_slot_t slot,
                     enum execute_flag_bits_t flag_bits);

void Print_Task_List(void);

// Pause execution of the current task for a specified number of ticks.
void Sleep(uint32_t ticks);

// Pause execution until scheduler won't wake the task up.
// void Pause();

// Try to wakeup the task from sleeping state.
uint32_t Wakeup(tid_t tid);

// Wait for task to terminate and return.
// Returns the task ID of the terminated task, or 0 if the task ID is invalid.
tid_t Wait(tid_t tid);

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
