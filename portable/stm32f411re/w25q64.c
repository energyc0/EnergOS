#include "w25q64.h"

#include <stdint.h>

#include "stm32f411xe.h"
#include "stm32f4xx_hal_def.h"
#include "stm32f4xx_hal_gpio.h"
#include "stm32f4xx_hal_spi.h"
#include "util/string.h"

#define CMD_JEDEC_ID (0x9F)
#define CMD_WRITE_ENABLE (0x06)
#define CMD_READ_STATUS_REGISTER1 (0x05)
#define CMD_READ_DATA (0x03)
#define CMD_PAGE_PROGRAM (0x02)
#define CMD_SECTOR_ERASE (0x20)
#define CMD_32KB_BLOCK_ERASE (0x52)
#define CMD_64KB_BLOCK_ERASE (0xD8)

#define BUSY_BIT (0x01)

void HAL_SPI_MspInit(SPI_HandleTypeDef *hspi) {
  GPIO_InitTypeDef gpio_init_struct = {0};
  if (hspi->Instance == SPI1) {
    __HAL_RCC_SPI1_CLK_ENABLE();
    __HAL_RCC_GPIOA_CLK_ENABLE();

    gpio_init_struct.Pin = GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7;
    gpio_init_struct.Mode = GPIO_MODE_AF_PP;  // Alternate function, push-pull
    gpio_init_struct.Pull = GPIO_NOPULL;
    gpio_init_struct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    gpio_init_struct.Alternate = GPIO_AF5_SPI1;  // AF number for SPI1
    HAL_GPIO_Init(GPIOA, &gpio_init_struct);
  }
}

static void CS_Low(w25q64_handle_t *dev) {
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
}

static void CS_High(w25q64_handle_t *dev) {
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
}

static void Send(w25q64_handle_t *dev, uint8_t cmd) {
  HAL_SPI_Transmit(dev->hspi, &cmd, sizeof(cmd), HAL_MAX_DELAY);
}

static void Send_Addr(w25q64_handle_t *dev, uint32_t addr) {
  uint8_t buf[3] = {(addr >> 16) & 0xFF, (addr >> 8) & 0xFF, addr & 0xFF};
  HAL_SPI_Transmit(dev->hspi, buf, sizeof(buf), HAL_MAX_DELAY);
}

static void Write_Enable(w25q64_handle_t *dev) {
  CS_Low(dev);
  Send(dev, CMD_WRITE_ENABLE);
  CS_High(dev);
}

static void Wait_Busy(w25q64_handle_t *dev) {
  while (pW25Q64_Is_Busy(dev)) {
  }
}

uint32_t pW25Q64_Init(w25q64_handle_t *dev, SPI_HandleTypeDef *hspi,
                      SPI_TypeDef *spi, GPIO_TypeDef *cs_port,
                      uint16_t cs_pin) {
  // NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
  memset(hspi, 0, sizeof(*hspi));
  // APB2 Bus - 100 MHz
  hspi->Instance = spi;
  hspi->Init.Mode = SPI_MODE_MASTER;
  hspi->Init.Direction = SPI_DIRECTION_2LINES;
  hspi->Init.DataSize = SPI_DATASIZE_8BIT;
  hspi->Init.CLKPolarity = SPI_POLARITY_LOW;  // CS is low (NSS)
  hspi->Init.CLKPhase = SPI_PHASE_1EDGE;      // Rising edge
  hspi->Init.NSS = SPI_NSS_SOFT;              // Programmable CS
  hspi->Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi->Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi->Init.TIMode = SPI_TIMODE_DISABLE;  // Motorolla SPI
  hspi->Init.CRCCalculation =
      SPI_CRCCALCULATION_DISABLE;  // Cyclic Redundancy Check - OFF
  hspi->Init.CRCPolynomial = 10;   // Standart polynomial

  // Return 0 on success, return 1 on failure
  if (HAL_SPI_Init(hspi) != HAL_OK) return 1;

  dev->cs_port = cs_port;
  dev->cs_pin = cs_pin;
  dev->hspi = hspi;
  CS_High(dev);
  return 0;
}

uint32_t pW25Q64_Read_JEDEC_ID(w25q64_handle_t *dev) {
  uint8_t buf[4];

  buf[0] = CMD_JEDEC_ID;
  CS_Low(dev);
  Send(dev, CMD_JEDEC_ID);
  HAL_SPI_Receive(dev->hspi, &buf[1], sizeof(uint8_t) * 3, HAL_MAX_DELAY);
  CS_High(dev);

  return ((uint32_t)buf[1] << 16) | ((uint32_t)buf[2] << 8) | buf[3];
}

void pW25Q64_Read(w25q64_handle_t *dev, uint32_t addr, uint8_t *buf,
                  size_t len) {
  Wait_Busy(dev);
  CS_Low(dev);
  Send(dev, CMD_READ_DATA);
  Send_Addr(dev, addr);

  size_t bytes_read = 0;
  while (bytes_read < len) {
    size_t remaining = len - bytes_read;
    uint16_t chunk_size =
        remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
    HAL_SPI_Receive(dev->hspi, &buf[bytes_read], chunk_size, HAL_MAX_DELAY);
    bytes_read += chunk_size;
  }

  CS_High(dev);
}

void pW25Q64_Write_Page(w25q64_handle_t *dev, uint32_t addr, const uint8_t *buf,
                        size_t len) {
  if (len > PAGESIZE_BYTES) len = PAGESIZE_BYTES;
  if (len == 0) return;

  Wait_Busy(dev);
  Write_Enable(dev);
  CS_Low(dev);
  Send(dev, CMD_PAGE_PROGRAM);
  Send_Addr(dev, addr);

  HAL_SPI_Transmit(dev->hspi, buf, (uint16_t)len, HAL_MAX_DELAY);

  CS_High(dev);
}

void pW25Q64_Write(w25q64_handle_t *dev, uint32_t addr, const uint8_t *buf,
                   size_t len) {
  for (size_t p = 0; p < len;) {
    size_t size = (len - p >= PAGESIZE_BYTES) ? PAGESIZE_BYTES : (len - p);
    pW25Q64_Write_Page(dev, addr + p, &buf[p], size);
    p += size;
  }
}
void pW25Q64_Erase_Sector_4KB(w25q64_handle_t *dev, uint32_t addr) {
  Wait_Busy(dev);
  Write_Enable(dev);
  CS_Low(dev);
  Send(dev, CMD_SECTOR_ERASE);
  Send_Addr(dev, addr);

  CS_High(dev);
}

void pW25Q64_Erase_Sector_32KB(w25q64_handle_t *dev, uint32_t addr) {
  Wait_Busy(dev);
  Write_Enable(dev);
  CS_Low(dev);
  Send(dev, CMD_32KB_BLOCK_ERASE);
  Send_Addr(dev, addr);

  CS_High(dev);
}

void pW25Q64_Erase_Sector_64KB(w25q64_handle_t *dev, uint32_t addr) {
  Wait_Busy(dev);
  Write_Enable(dev);
  CS_Low(dev);
  Send(dev, CMD_64KB_BLOCK_ERASE);
  Send_Addr(dev, addr);

  CS_High(dev);
}

uint32_t pW25Q64_Is_Busy(w25q64_handle_t *dev) {
  uint8_t status;
  CS_Low(dev);
  Send(dev, CMD_READ_STATUS_REGISTER1);
  HAL_SPI_Receive(dev->hspi, &status, sizeof(status), HAL_MAX_DELAY);
  CS_High(dev);
  return status & BUSY_BIT;
}