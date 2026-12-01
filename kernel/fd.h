#ifndef FD_H
#define FD_H

/*
    Low level file descriptor management for kernel.
    Using global file descriptor table, each task can allocate a file descriptor
    and use it to read/write data.
*/

#include <stdint.h>

enum fd_type { FD_TYPE_UNUSED, FD_TYPE_UART, FD_TYPE_FILE };
enum fd_entry_flags {
  FDFL_USED = (1 << 0),
  FDFL_READABLE = (1 << 1),
  FDFL_WRITABLE = (1 << 2),
  FDFL_GLOBAL =
      (1 << 3),  // File descriptor can be used by any task, not just the owner.
};

struct fd_ops {
  uint32_t (*read)(void* context, void* buf, uint32_t len);
  uint32_t (*write)(void* context, void* buf, uint32_t len);
};

// Try to allocate a file descriptor.
// Returns the fd number on success, -1 on failure.
int Alloc_Fd(enum fd_type type, enum fd_entry_flags flags, struct fd_ops* ops,
             void* context);

// Read from a file descriptor (wrapper function).
// Return the number of bytes read, or -1 on failure (invalid descriptor).
uint32_t Read_Fd(int fd, void* buf, uint32_t len);

// Write to a file descriptor (wrapper function).
// Return the number of bytes written, or -1 on failure (invalid descriptor).
uint32_t Write_Fd(int fd, void* buf, uint32_t len);

// Free a file descriptor.
// Returns 0 on success, -1 on failure (invalid descriptor).
int Free_Fd(int fd);

#endif