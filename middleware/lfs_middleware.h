#ifndef LFS_MIDDLEWARE_H
#define LFS_MIDDLEWARE_H

#include "kernel/typedefs.h"
#include "lfs_config.h"
#include "LittleFS/lfs.h"

struct fs_file;

// Implemented by the selected platform backend. The config must remain valid
// for the lifetime of the mounted filesystem.
eos_err_code_t LFS_Mid_Init(struct lfs_config *config);

#endif