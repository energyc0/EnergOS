#ifndef W25Q64_H
#define W25Q64_H

#include <stdint.h>

#include "stm32f4xx_hal.h"

#define MEMORY_CAPACITY_BYTES (1 << 23)                           // 8 MB
#define PAGESIZE_BYTES (1 << 8)                                   // 256 bytes
#define PAGES_COUNT (MEMORY_CAPACITY_BYTES / PAGESIZE_BYTES)      // 32768
#define SECTOR_SIZE_BYTES (1 << 12)                               // 4 KB
#define SECTOR_COUNT (MEMORY_CAPACITY_BYTES / SECTOR_SIZE_BYTES)  // 2048
#define WEAR_LEVELING (500)  // wear leveling limit

#define STATIC_READ_BUF_SIZE PAGESIZE_BYTES
#define STATIC_PROG_BUF_SIZE PAGESIZE_BYTES
// lookahead buffer must be a multiple of 32, also it has uint32_t type
#define STATIC_LOOKAHEAD_BUF_SIZE (PAGESIZE_BYTES / sizeof(uint32_t))

#define FS_CONTEXT 0

#define W25Q64_JEDEC_ID (0xEF4017)

typedef struct {
  SPI_HandleTypeDef *hspi;
  GPIO_TypeDef *cs_port;
  uint16_t cs_pin;
} w25q64_handle_t;

/*
  Initialize w25q64_handle_t and SPI_HandleTypeDef with given SPI_TypeDef and
  pin. Pin must be configured before using pW25Q64_Init()! Return 0 on success,
  return 1 on failure.
*/
uint32_t pW25Q64_Init(w25q64_handle_t *dev, SPI_HandleTypeDef *hspi,
                      SPI_TypeDef *spi, GPIO_TypeDef *cs_port, uint16_t cs_pin);

// Reads JEDEC_ID that must be 0x00EF4017
uint32_t pW25Q64_Read_JEDEC_ID(w25q64_handle_t *dev);

void pW25Q64_Read(w25q64_handle_t *dev, uint32_t addr, uint8_t *buf,
                  uint32_t len);

// Write operations be used after erase commands.

// Write page to the given address, if more length than 256 is given, then
// truncate. If len == 0, then write nothing.
void pW25Q64_Write_Page(w25q64_handle_t *dev, uint32_t addr, const uint8_t *buf,
                        uint16_t len);

// Write len bytes from buf to the given address.
// If len == 0, do nothing.
void pW25Q64_Write(w25q64_handle_t *dev, uint32_t addr, const uint8_t *buf,
                   uint16_t len);

// Return 1 on write operation executing, return 0 when cycle is finished and
// ready to accept other commands again.
uint32_t pW25Q64_Is_Busy(w25q64_handle_t *dev);

// Before erasing 4KB, 32KB or 64 KB need to wait for operation to complete.
// You need to use pW25Q64_Is_Busy() while

void pW25Q64_Erase_Sector_4KB(w25q64_handle_t *dev, uint32_t addr);
void pW25Q64_Erase_Sector_32KB(w25q64_handle_t *dev, uint32_t addr);
void pW25Q64_Erase_Sector_64KB(w25q64_handle_t *dev, uint32_t addr);

#endif