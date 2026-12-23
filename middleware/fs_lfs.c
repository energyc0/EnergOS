#include "fs.h"
#include <stdint.h>

#include "third_party/LittleFS/lfs.h"
#include "lfs_middleware.h"
#include "portable/kernel_config.h"
#include "util/slab.h"
#include "kernel/typedefs.h"

struct fs_file {
  lfs_file_t impl;
  struct lfs_file_config config;
  char buf[LFS_OPEN_FILE_BUF_SIZE];
  fs_open_flags flags;
};

static struct fs_file fs_files[FD_NUM];

static slab_t files_slab;

static lfs_t lfs;
static struct lfs_config lfs_config;

static eos_err_code_t Map_Lfs_Error(int err) {
  switch (err) {
    case LFS_ERR_OK:
      return EOS_ERR_OK;
    case LFS_ERR_NOENT:
      return EOS_ERR_NO_ENTRY;
    case LFS_ERR_EXIST:
      return EOS_ERR_EXIST;
    case LFS_ERR_NOTDIR:
    case LFS_ERR_ISDIR:
    case LFS_ERR_INVAL:
    case LFS_ERR_NAMETOOLONG:
      return EOS_ERR_INVALID_ARGUMENT;
    case LFS_ERR_BADF:
      return EOS_ERR_BAD_FD;
    case LFS_ERR_NOMEM:
      return EOS_ERR_NO_MEM;
    case LFS_ERR_NOSPC:
      return EOS_ERR_NO_MEM;
    case LFS_ERR_IO:
      return EOS_ERR_IO;
    case LFS_ERR_CORRUPT:
      return EOS_ERR_FAULT;
    default:
      return EOS_ERR_ERROR;
  }
}

eos_err_code_t FS_Init(void) {
  eos_err_code_t init_result = LFS_Mid_Init(&lfs_config);
  if (init_result != EOS_ERR_OK) return init_result;

  int err = lfs_mount(&lfs, &lfs_config);

  // reformat if we can't mount the filesystem
  // this should only happen on the first boot
  if (err) {
    err = lfs_format(&lfs, &lfs_config);
    if (err) return Map_Lfs_Error(err);
    err = lfs_mount(&lfs, &lfs_config);
    if (err) return Map_Lfs_Error(err);
  }

  return Slab_Init(&files_slab, fs_files, sizeof(fs_files),
                   sizeof(fs_files[0]));
}

struct fs_file *FS_Open(const char *path, fs_open_flags flags) {
  if (path == 0) return 0;
  struct fs_file *file = Slab_Alloc(&files_slab);
  if (file == 0) return 0;
  file->config = (struct lfs_file_config){.buffer = file->buf};
  if (lfs_file_opencfg(&lfs, &file->impl, path, flags, &file->config) < 0) {
    Slab_Free(&files_slab, file);
    return 0;
  }
  file->flags = flags;
  return file;
}

eos_err_code_t FS_Close(struct fs_file *file) {
  if (file == 0) return EOS_ERR_INVALID_ARGUMENT;
  int err = lfs_file_close(&lfs, &file->impl);
  // LittleFS detaches the handle even if the final sync failed.
  eos_err_code_t result = Slab_Free(&files_slab, file);
  if (err != 0) return Map_Lfs_Error(err);
  return result == EOS_ERR_OK ? EOS_ERR_OK : EOS_ERR_FAULT;
}

size_t FS_Read(struct fs_file *file, void *buf, size_t len) {
  if (file == 0 || (buf == 0 && len != 0))
    return (size_t)EOS_ERR_INVALID_ARGUMENT;
  if ((file->flags & FS_O_READ) == 0) return (size_t)EOS_ERR_BAD_FD;
  lfs_ssize_t result = lfs_file_read(&lfs, &file->impl, buf, len);
  if (result < 0) return (size_t)Map_Lfs_Error((int)result);
  return (size_t)result;
}

size_t FS_Write(struct fs_file *file, const void *buf, size_t len) {
  if (file == 0 || (buf == 0 && len != 0))
    return (size_t)EOS_ERR_INVALID_ARGUMENT;
  if ((file->flags & FS_O_WRITE) == 0) return (size_t)EOS_ERR_BAD_FD;
  lfs_ssize_t result = lfs_file_write(&lfs, &file->impl, buf, len);
  if (result < 0) return (size_t)Map_Lfs_Error((int)result);
  return (size_t)result;
}

eos_err_code_t FS_Sync(struct fs_file *file) {
  if (file == 0) return EOS_ERR_INVALID_ARGUMENT;
  return Map_Lfs_Error(lfs_file_sync(&lfs, &file->impl));
}

eos_err_code_t FS_Get_Free_Space(uint32_t *free_bytes) {
  if (free_bytes == 0) return EOS_ERR_INVALID_ARGUMENT;

  lfs_ssize_t used_blocks = lfs_fs_size(&lfs);
  if (used_blocks < 0) return Map_Lfs_Error((int)used_blocks);
  if ((uint32_t)used_blocks >= lfs_config.block_count) {
    *free_bytes = 0;
    return EOS_ERR_OK;
  }

  uint32_t available_blocks = lfs_config.block_count - (uint32_t)used_blocks;
  *free_bytes = available_blocks * lfs_config.block_size;
  return EOS_ERR_OK;
}

off_t FS_File_Size(struct fs_file *file) {
  if (file == 0) return EOS_ERR_INVALID_ARGUMENT;
  lfs_ssize_t result = lfs_file_size(&lfs, &file->impl);
  if (result < 0) return Map_Lfs_Error((int)result);
  return result;
}

off_t FS_Seek(struct fs_file *file, off_t offset, enum seek_mode whence) {
  if (file == 0 || (uint32_t)whence > (uint32_t)FS_SEEK_END)
    return EOS_ERR_INVALID_ARGUMENT;
  // whence has the same values as whence in lfs
  lfs_soff_t result = lfs_file_seek(&lfs, &file->impl, offset, whence);
  if (result < 0) return Map_Lfs_Error((int)result);
  return result;
}
