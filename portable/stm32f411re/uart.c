#include "uart.h"

#include <stdint.h>

#include "kassert.h"
#include "kernel_config.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_hal_uart.h"
#include "stm32f4xx_hal_usart.h"
#include "util/string.h"
#include "util/util.h"
#include "typedefs.h"
#include "portable/uart.h"

static UART_HandleTypeDef channel_to_handler[UART_CHANNEL_COUNT];

static USART_TypeDef *const channel_to_usart[UART_CHANNEL_COUNT] = {
    [UART_CHANNEL_USER] = USART_USER,
    [UART_CHANNEL_FILE] = USART_FILE,
};

// Return UART handler or NULL on error
static UART_HandleTypeDef *Get_UART_Handler(uart_channel_t channel) {
  if ((unsigned)channel >= UART_CHANNEL_COUNT) return 0;
  return &channel_to_handler[channel];
}

// Return 1 on success,
// 0 on initialization failure,
// -1 on undefined uart channel.
static int UART_Handler_Init(uart_channel_t channel) {
  UART_HandleTypeDef *handler = Get_UART_Handler(channel);
  if (handler == 0) return -1;
  USART_TypeDef *usart = channel_to_usart[channel];

  GPIO_InitTypeDef gpio_init_struct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  switch ((uintptr_t)usart) {
    case (uintptr_t)USART1:
      __HAL_RCC_USART1_CLK_ENABLE();
      gpio_init_struct.Pin = GPIO_PIN_9 | GPIO_PIN_10;
      gpio_init_struct.Alternate = GPIO_AF7_USART1;
      break;
    case (uintptr_t)USART2:
      __HAL_RCC_USART2_CLK_ENABLE();
      gpio_init_struct.Pin = GPIO_PIN_2 | GPIO_PIN_3;
      gpio_init_struct.Alternate = GPIO_AF7_USART2;
      break;
    case (uintptr_t)USART6:
      __HAL_RCC_USART6_CLK_ENABLE();
      gpio_init_struct.Pin = GPIO_PIN_11 | GPIO_PIN_12;
      gpio_init_struct.Alternate = GPIO_AF8_USART6;
      break;
    default:
      return -1;
  }

  gpio_init_struct.Mode = GPIO_MODE_AF_PP;
  gpio_init_struct.Pull = GPIO_PULLUP;
  gpio_init_struct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(GPIOA, &gpio_init_struct);

  handler->Instance = usart;
  handler->Init.BaudRate = BAUDRATE;
  handler->Init.WordLength = UART_WORDLENGTH_8B;
  handler->Init.StopBits = UART_STOPBITS_1;
  handler->Init.Parity = UART_PARITY_NONE;
  handler->Init.Mode = UART_MODE_TX_RX;
  handler->Init.HwFlowCtl = UART_HWCONTROL_NONE;
  handler->Init.OverSampling = UART_OVERSAMPLING_16;

  return HAL_UART_Init(handler) == HAL_OK;
}

int pUART_Init(void) {
  return UART_Handler_Init(UART_CHANNEL_USER) &&
         UART_Handler_Init(UART_CHANNEL_FILE);
}

uint32_t pUART_Send(uart_channel_t channel, const uint8_t *data,
                    size_t length) {
  UART_HandleTypeDef *handler = Get_UART_Handler(channel);
  if (handler == 0) return 0;
  if (length == 0) return 0;
  if (data == NULL) return 0;

  size_t sent = 0;
  while (sent < length) {
    size_t remaining = length - sent;
    uint16_t chunk_size =
        remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
    HAL_StatusTypeDef status = HAL_UART_Transmit(
        handler, (uint8_t *)&data[sent], chunk_size, HAL_MAX_DELAY);
    if (status == HAL_BUSY) {
      return sent == 0 ? UINT32_MAX : (uint32_t)sent;
    }
    if (status != HAL_OK) {
      return (uint32_t)sent;
    }
    sent += chunk_size;
  }
  return (uint32_t)sent;
}

uint32_t pUART_Send_Byte(uart_channel_t channel, uint8_t byte) {
  UART_HandleTypeDef *handler = Get_UART_Handler(channel);
  if (handler == 0) return 0;
  HAL_StatusTypeDef status =
      HAL_UART_Transmit(handler, &byte, 1, HAL_MAX_DELAY);
  switch (status) {
    case HAL_OK:
      return 1;
    case HAL_BUSY:
      return -1;
    default:
      return 0;
  }
}

uint32_t pUART_Send_String(uart_channel_t channel, const uint8_t *str) {
  if (str == NULL) return 0;
  return pUART_Send(channel, str, strlen((const char *)str));
}

uint32_t pUART_Receive(uart_channel_t channel, uint8_t *buf, size_t size,
                       uint32_t timeout_ms) {
  UART_HandleTypeDef *handler = Get_UART_Handler(channel);
  if (handler == 0) return 0;
  if (buf == NULL || size == 0) return 0;

  size_t bytes_read = 0;
  while (bytes_read < size) {
    size_t remaining = size - bytes_read;
    uint16_t chunk_size =
        remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
    HAL_StatusTypeDef status =
        HAL_UART_Receive(handler, &buf[bytes_read], chunk_size, timeout_ms);
    if (status == HAL_BUSY || status == HAL_ERROR) return (uint32_t)bytes_read;

    bytes_read += chunk_size - handler->RxXferCount;
    if (status != HAL_OK) return (uint32_t)bytes_read;
  }
  return (uint32_t)bytes_read;
}

uint32_t pUART_Send_Hex(uart_channel_t channel, uint32_t value) {
  char buffer[HEX_BUFFER_SIZE];
  itox(value, buffer, sizeof(buffer));
  return pUART_Send_String(channel, (const uint8_t *)buffer);
}

uint32_t pUART_Send_Int(uart_channel_t channel, int32_t value) {
  char buffer[INT_BUFFER_SIZE];
  itoa(value, buffer, sizeof(buffer));
  return pUART_Send_String(channel, (const uint8_t *)buffer);
}