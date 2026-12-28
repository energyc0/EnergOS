#ifndef FD_H
#define FD_H

#include <stddef.h>

/*
    Low level file descriptor management for kernel.
    Using global file descriptor table, each task can allocate a file descriptor
    and use it to read/write data.
    User can free stdin, stdout and stderr file descriptors.
*/

#include <stdint.h>
#include "kernel/typedefs.h"
#include "user/typedefs.h"

enum fd_type {
  FD_TYPE_INVALID = 0,  // Invalid file descriptor type
  FD_TYPE_UART_QUEUE =
      1,  // Messages to uart are placed to a queue, all special
          // characters as '\n' are translated into \r\n.
  FD_TYPE_UART_DIRECT = 2,  // Messages are sent directly to uart, all special
                            // characters as '\n' are not translated into \r\n.
  FD_TYPE_FILE = 3,
  FD_TYPE_RM_GPIO = 4
};

typedef uint32_t fd_entry_flags;

#define FDFL_USED ((fd_entry_flags)(1 << 0))
#define FDFL_READABLE ((fd_entry_flags)(1 << 1))
#define FDFL_WRITABLE ((fd_entry_flags)(1 << 2))
#define FDFL_GLOBAL \
  ((fd_entry_flags)(1 << 3))  // File descriptor can be used by any task, not
                              // just the owner.;

struct fd_ops {
  size_t (*read)(void* context, void* buf, size_t len);
  size_t (*write)(void* context, const void* buf, size_t len);
  eos_err_code_t (*close)(void* context);
};

// Initialize the reserved standard descriptors shared by all tasks.
eos_err_code_t Init_Fd_Table(void);

// Try to allocate a file descriptor.
// init_fd is a function that passed to initialize the file descriptor internals
// Returns the fd number on success, -1 on failure.
int Alloc_Fd(enum fd_type type, fd_entry_flags flags, void* context);

// Read from a file descriptor (wrapper function).
// Return the number of bytes read, or -1 on failure (invalid descriptor).
size_t Read_Fd(int fd, void* buf, size_t len);

// Write to a file descriptor (wrapper function).
// Return the number of bytes written, or -1 on failure (invalid descriptor).
size_t Write_Fd(int fd, const void* buf, size_t len);

// Close and release all non-global descriptors owned by the given task.
void Fd_Release_Task(tid_t tid);

// Get context of a descriptor with a required type and access flags.
// The caller must own the descriptor or it must be global.
eos_err_code_t Get_Fd_Context(int fd, enum fd_type type, fd_entry_flags access,
                              void** context);

// Get type of the given fd, return 0 on invalid file descriptor.
enum fd_type Get_Type_Fd(int fd);

// Return size of the given file or a negative value on failure.
size_t Size_Fd(int fd);

// Change the position of the file
//
// The change in position is determined by the offset and whence flag.
// Returns the new position of the file, or a negative error code on failure.
off_t Seek_Fd(int fd, off_t offset, enum seek_mode whence);

// Detach the descriptor, then close the file or release the GPIO.
// UART channels are shared and stay active. A file close error is returned
// to the caller, but the descriptor is consumed even on a flush failure.
eos_err_code_t Close_Fd(int fd);

int Open_Fd(const char* filename, fs_open_flags flags);

#endif