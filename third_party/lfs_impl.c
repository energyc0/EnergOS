#include <stdint.h>

#include "LittleFS/lfs.h"
#include "portable/kernel_config.h"

#ifdef W25Q64
#include "portable/stm32f411re/w25q64.h"

int lfs_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
             void *buffer, lfs_size_t size) {
  uint32_t addr = (c->block_size * block) + off;
  W25Q64_Read((W25Q64_Handle *)c->context, addr, buffer, size);
  return LFS_ERR_OK;
}

int lfs_prog(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
             const void *buffer, lfs_size_t size) {
  uint32_t addr = c->block_size * block + off;
  W25Q64_Write((W25Q64_Handle *)c->context, addr, buffer, size);
  return LFS_ERR_OK;
}

int lfs_erase(const struct lfs_config *c, lfs_block_t block) {
  uint32_t addr = c->block_size * block;
  // block = 4 KB
  W25Q64_EraseSector4KB((W25Q64_Handle *)c->context, addr);
  return LFS_ERR_OK;
}

int lfs_sync(const struct lfs_config *c) {
  (void)c;
  return LFS_ERR_OK;
}

#endif

static uint8_t lfs_read_buf[STATIC_READ_BUF_SIZE];
static uint8_t lfs_prog_buf[STATIC_PROG_BUF_SIZE];

static uint32_t lfs_lookahead_buf[STATIC_LOOKAHEAD_BUF_SIZE];

const struct lfs_config cfg = {
    .context = FS_CONTEXT,
    .read = lfs_read,
    .prog = lfs_prog,
    .erase = lfs_erase,
    .sync = lfs_sync,

    // Memory parameters
    .read_size = PAGESIZE_BYTES,
    .prog_size = PAGESIZE_BYTES,
    .block_size = SECTOR_SIZE_BYTES,
    .block_count = SECTOR_COUNT,
    .cache_size = PAGESIZE_BYTES,
    .lookahead_size = sizeof(lfs_lookahead_buf),
    .block_cycles = WEAR_LEVELING,

    // Static buffers (no malloc)
    .read_buffer = lfs_read_buf,
    .prog_buffer = lfs_prog_buf,
    .lookahead_buffer = lfs_lookahead_buf,
};