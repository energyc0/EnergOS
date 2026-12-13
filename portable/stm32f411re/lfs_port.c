#include "kernel/typedefs.h"
#include "lfs_middleware.h"
#include "w25q64.h"

#define W25Q64_SPI SPI1
#define CS_PIN GPIO_PIN_4
#define CS_PORT GPIOA
#define CS_GPIO_CLK_ENABLE() __HAL_RCC_GPIOA_CLK_ENABLE()

static SPI_HandleTypeDef spi_handle;
static w25q64_handle_t flash;

static uint8_t read_buffer[STATIC_READ_BUF_SIZE];
static uint8_t prog_buffer[STATIC_PROG_BUF_SIZE];
static uint32_t lookahead_buffer[STATIC_LOOKAHEAD_BUF_SIZE];

static int W25Q64_LFS_Prog(const struct lfs_config *c, lfs_block_t block,
                           lfs_off_t off, const void *buffer, lfs_size_t size) {
  uint32_t addr = (c->block_size * block) + off;
  pW25Q64_Write(&flash, addr, buffer, size);
  return LFS_ERR_OK;
}

static int W25Q64_LFS_Read(const struct lfs_config *c, lfs_block_t block,
                           lfs_off_t off, void *buffer, lfs_size_t size) {
  uint32_t addr = (c->block_size * block) + off;
  pW25Q64_Read(&flash, addr, buffer, size);
  return LFS_ERR_OK;
}

static int W25Q64_LFS_Erase(const struct lfs_config *c, lfs_block_t block) {
  uint32_t addr = c->block_size * block;
  pW25Q64_Erase_Sector_4KB(&flash, addr);
  return LFS_ERR_OK;
}

static int W25Q64_LFS_Sync(const struct lfs_config *c) {
  (void)c;
  return LFS_ERR_OK;
}

eos_err_code_t LFS_Mid_Init(struct lfs_config *config) {
  if (config == 0) return EOS_ERR_INVALID_ARGUMENT;

  CS_GPIO_CLK_ENABLE();
  GPIO_InitTypeDef gpio_init = {0};
  gpio_init.Pin = CS_PIN;
  gpio_init.Pull = GPIO_PULLUP;
  gpio_init.Mode = GPIO_MODE_OUTPUT_PP;
  gpio_init.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(CS_PORT, &gpio_init);

  if (pW25Q64_Init(&flash, &spi_handle, W25Q64_SPI, CS_PORT, CS_PIN) != 0 ||
      pW25Q64_Read_JEDEC_ID(&flash) != W25Q64_JEDEC_ID) {
    return EOS_ERR_IO;
  }

  *config = (struct lfs_config){
      .context = &flash,
      .read = W25Q64_LFS_Read,
      .prog = W25Q64_LFS_Prog,
      .erase = W25Q64_LFS_Erase,
      .sync = W25Q64_LFS_Sync,
      .read_size = PAGESIZE_BYTES,
      .prog_size = PAGESIZE_BYTES,
      .block_size = SECTOR_SIZE_BYTES,
      .block_count = SECTOR_COUNT,
      .cache_size = PAGESIZE_BYTES,
      .lookahead_size = sizeof(lookahead_buffer),
      .block_cycles = WEAR_LEVELING,
      .read_buffer = read_buffer,
      .prog_buffer = prog_buffer,
      .lookahead_buffer = lookahead_buffer,
  };

  return EOS_ERR_OK;
}