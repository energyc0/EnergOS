#include "fs.h"
#include <stdint.h>

#include "third_party/LittleFS/lfs.h"
#include "lfs_middleware.h"
#include "portable/kernel_config.h"
#include "slab.h"

struct fs_file {
  lfs_file_t impl;
  char buf[LFS_OPEN_FILE_BUF_SIZE];
  fs_open_flags flags;
};

static struct fs_file fs_files[FD_NUM];

static slab_t files_slab;

static lfs_t lfs;
static struct lfs_config lfs_config;

int FS_Init(void) {
  int err = LFS_Mid_Init(&lfs_config);
  if (err != 0) return err;

  err = lfs_mount(&lfs, &lfs_config);

  // reformat if we can't mount the filesystem
  // this should only happen on the first boot
  if (err) {
    err = lfs_format(&lfs, &lfs_config);
    if (err) return err;
    err = lfs_mount(&lfs, &lfs_config);
  }

  err = Slab_Init(&files_slab, fs_files, sizeof(fs_files), sizeof(fs_files[0]));

  return err;
}

struct fs_file *FS_Open(const char *path, fs_open_flags flags) {
  if (path == 0) return 0;
  struct fs_file *file = Slab_Alloc(&files_slab);
  if (file == 0) return 0;
  struct lfs_file_config file_cfg = {.buffer = file->buf};
  if (lfs_file_opencfg(&lfs, &file->impl, path, flags, &file_cfg) < 0) {
    Slab_Free(&files_slab, file);
    return 0;
  }
  file->flags = flags;
  return file;
}

int FS_Close(struct fs_file *file) {
  if (file == 0) return LFS_ERR_INVAL;
  int err = lfs_file_close(&lfs, &file->impl);
  if (err != 0) return err;
  return Slab_Free(&files_slab, file) ? 0 : -1;
}

int FS_Read(struct fs_file *file, void *buf, size_t len) {
  if (file == 0 || (buf == 0 && len != 0)) return LFS_ERR_INVAL;
  if ((file->flags & FS_O_READ) == 0) return LFS_ERR_BADF;
  return lfs_file_read(&lfs, &file->impl, buf, len);
}

int FS_Write(struct fs_file *file, const void *buf, size_t len) {
  if (file == 0 || (buf == 0 && len != 0)) return LFS_ERR_INVAL;
  if ((file->flags & FS_O_WRITE) == 0) return LFS_ERR_BADF;
  return lfs_file_write(&lfs, &file->impl, buf, len);
}

int FS_Sync(struct fs_file *file) {
  if (file == 0) return LFS_ERR_INVAL;
  return lfs_file_sync(&lfs, &file->impl);
}

int FS_Get_Free_Space(uint32_t *free_bytes) {
  if (free_bytes == 0) return LFS_ERR_INVAL;

  lfs_ssize_t used_blocks = lfs_fs_size(&lfs);
  if (used_blocks < 0) return (int)used_blocks;
  if ((uint32_t)used_blocks >= lfs_config.block_count) {
    *free_bytes = 0;
    return 0;
  }

  uint32_t available_blocks = lfs_config.block_count - (uint32_t)used_blocks;
  *free_bytes = available_blocks * lfs_config.block_size;
  return 0;
}

off_t FS_File_Size(struct fs_file *file) {
  if (file == 0) return LFS_ERR_INVAL;
  return (off_t)lfs_file_size(&lfs, &file->impl);
}

off_t FS_Seek(struct fs_file *file, off_t offset, enum seek_mode whence) {
  if (file == 0 || (uint32_t)whence > (uint32_t)FS_SEEK_END)
    return LFS_ERR_INVAL;
  // whence has the same values as whence in lfs
  return (off_t)lfs_file_seek(&lfs, &file->impl, offset, whence);
}
