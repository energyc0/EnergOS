#ifndef FS_H
#define FS_H

#include <stddef.h>
#include <stdint.h>

/*
    File system middleware for filesystem.
*/

#include "kernel/typedefs.h"

struct fs_file;

// Return 0 on success, negative on error
eos_err_code_t FS_Init(void);

// Return fs_file handler
struct fs_file *FS_Open(const char *path, fs_open_flags flags);

// Close a file and release its handler.
eos_err_code_t FS_Close(struct fs_file *file);

// Read data from file
//
// Takes a buffer and size indicating where to store the read data.
// Returns the number of bytes read, or a negative error code on failure.
size_t FS_Read(struct fs_file *file, void *buf, size_t len);

// Write data to file
//
// Takes a buffer and size indicating the data to write. The file will not
// actually be updated on the storage until either sync or close is called.
//
// Returns the number of bytes written, or a negative error code on failure.
size_t FS_Write(struct fs_file *file, const void *buf, size_t len);

// Synchronize a file on storage
//
// Any pending writes are written out to storage.
// Returns a negative error code on failure.
eos_err_code_t FS_Sync(struct fs_file *file);

// Return a conservative estimate of available file data space in bytes.
// Returns 0 on success, negative on error.
eos_err_code_t FS_Get_Free_Space(uint32_t *free_bytes);

// Return the size of the file
//
// Similar to FS_Seek(file, 0, LFS_SEEK_END)
// Returns the size of the file, or a negative error code on failure.
off_t FS_File_Size(struct fs_file *file);

// Change the position of the file
//
// The change in position is determined by the offset and whence flag.
// Returns the new position of the file, or a negative error code on failure.
off_t FS_Seek(struct fs_file *file, off_t offset, enum seek_mode whence);

#endif