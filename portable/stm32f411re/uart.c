#include "uart.h"

#include <stdint.h>

#include "kassert.h"
#include "kernel_config.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_hal_cortex.h"
#include "stm32f4xx_hal_def.h"
#include "stm32f4xx_hal_dma.h"
#include "stm32f4xx_hal_rcc.h"
#include "stm32f4xx_hal_uart.h"
#include "stm32f4xx_hal_usart.h"
#include "util/string.h"
#include "util/util.h"
#include "typedefs.h"
#include "portable/uart.h"

/*
  DMA2_Stream2 -> RX USART1
  DMA2_Stream7 -> TX USART1
  DMA1_Stream5 -> RX USART2
  DMA1_Stream6 -> TX USART2
*/

struct UART_HandlerDMA {
  UART_HandleTypeDef handler;

  DMA_HandleTypeDef dma_rx;
  char rx_buf[UART_DMA_RX_BUF_SIZE];

  DMA_HandleTypeDef dma_tx;
  char tx_buf[UART_DMA_TX_BUF_SIZE];

  USART_TypeDef *const usart;
};

static struct UART_HandlerDMA channel_to_handler[UART_CHANNEL_COUNT] = {
    [UART_CHANNEL_USER] = {.usart = USART_USER},
    [UART_CHANNEL_FILE] = {.usart = USART_FILE}};

// Return UART handler or NULL on error
static struct UART_HandlerDMA *Get_UART_Handler_DMA(uart_channel_t channel) {
  if ((unsigned)channel >= UART_CHANNEL_COUNT) return 0;
  return &channel_to_handler[channel];
}

#define UART_DMA_IRQ(_stream, _ch, _dir)                     \
  void _stream##_IRQHandler(void) {                          \
    HAL_DMA_IRQHandler(&channel_to_handler[_ch].dma_##_dir); \
  }

UART_DMA_IRQ(DMA2_Stream2, UART_CHANNEL_FILE, rx)
UART_DMA_IRQ(DMA2_Stream7, UART_CHANNEL_FILE, tx)
UART_DMA_IRQ(DMA1_Stream5, UART_CHANNEL_USER, rx)
UART_DMA_IRQ(DMA1_Stream6, UART_CHANNEL_USER, tx)

static UART_HandleTypeDef *Get_UART_Handle(uart_channel_t channel) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return 0;
  return &uart_handler_dma->handler;
}

static int UART_DMA_Init(DMA_HandleTypeDef *dma, DMA_Stream_TypeDef *stream,
                         uint32_t channel, uint32_t direction, uint32_t mode) {
  dma->Instance = stream;
  dma->Init.Channel = channel;
  dma->Init.Direction = direction;
  dma->Init.PeriphInc = DMA_PINC_DISABLE;
  dma->Init.MemInc = DMA_MINC_ENABLE;
  dma->Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
  dma->Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
  dma->Init.Mode = mode;
  dma->Init.Priority = DMA_PRIORITY_LOW;
  dma->Init.FIFOMode = DMA_FIFOMODE_DISABLE;
  dma->Init.FIFOThreshold = DMA_FIFO_THRESHOLD_FULL;
  dma->Init.MemBurst = DMA_MBURST_SINGLE;
  dma->Init.PeriphBurst = DMA_PBURST_SINGLE;
  return HAL_DMA_Init(dma) == HAL_OK;
}

static int UART_Common_Init(struct UART_HandlerDMA *uart_handler_dma,
                            uint32_t pin, uint32_t alternate) {
  UART_HandleTypeDef *handler = &uart_handler_dma->handler;
  GPIO_InitTypeDef gpio_init_struct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  gpio_init_struct.Pin = pin;
  gpio_init_struct.Mode = GPIO_MODE_AF_PP;
  gpio_init_struct.Pull = GPIO_PULLUP;
  gpio_init_struct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio_init_struct.Alternate = alternate;
  HAL_GPIO_Init(GPIOA, &gpio_init_struct);

  handler->Instance = uart_handler_dma->usart;
  handler->Init.BaudRate = BAUDRATE;
  handler->Init.WordLength = UART_WORDLENGTH_8B;
  handler->Init.StopBits = UART_STOPBITS_1;
  handler->Init.Parity = UART_PARITY_NONE;
  handler->Init.Mode = UART_MODE_TX_RX;
  handler->Init.HwFlowCtl = UART_HWCONTROL_NONE;
  handler->Init.OverSampling = UART_OVERSAMPLING_16;

  return HAL_UART_Init(handler) == HAL_OK;
}

static int USART1_Init(struct UART_HandlerDMA *uart_handler_dma) {
  __HAL_RCC_USART1_CLK_ENABLE();
  __HAL_RCC_DMA2_CLK_ENABLE();

  if (!UART_DMA_Init(&uart_handler_dma->dma_rx, DMA2_Stream2, DMA_CHANNEL_4,
                     DMA_PERIPH_TO_MEMORY, DMA_CIRCULAR) ||
      !UART_DMA_Init(&uart_handler_dma->dma_tx, DMA2_Stream7, DMA_CHANNEL_4,
                     DMA_MEMORY_TO_PERIPH, DMA_NORMAL)) {
    return 0;
  }
  // Link DMA to USART handler
  __HAL_LINKDMA(&uart_handler_dma->handler, hdmatx, uart_handler_dma->dma_tx);
  __HAL_LINKDMA(&uart_handler_dma->handler, hdmarx, uart_handler_dma->dma_rx);

  // Enable interrupts
  HAL_NVIC_SetPriority(DMA2_Stream2_IRQn, UART_DMA_RX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_RX_IRQ_SUB_PRIORITY);
  HAL_NVIC_SetPriority(DMA2_Stream7_IRQn, UART_DMA_TX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_TX_IRQ_SUB_PRIORITY);
  HAL_NVIC_EnableIRQ(DMA2_Stream2_IRQn);
  HAL_NVIC_EnableIRQ(DMA2_Stream7_IRQn);

  return UART_Common_Init(uart_handler_dma, GPIO_PIN_9 | GPIO_PIN_10,
                          GPIO_AF7_USART1);
}

static int USART2_Init(struct UART_HandlerDMA *uart_handler_dma) {
  __HAL_RCC_USART2_CLK_ENABLE();
  __HAL_RCC_DMA1_CLK_ENABLE();

  if (!UART_DMA_Init(&uart_handler_dma->dma_rx, DMA1_Stream5, DMA_CHANNEL_4,
                     DMA_PERIPH_TO_MEMORY, DMA_CIRCULAR) ||
      !UART_DMA_Init(&uart_handler_dma->dma_tx, DMA1_Stream6, DMA_CHANNEL_4,
                     DMA_MEMORY_TO_PERIPH, DMA_NORMAL)) {
    return 0;
  }

  // Link DMA to USART handler
  __HAL_LINKDMA(&uart_handler_dma->handler, hdmatx, uart_handler_dma->dma_tx);
  __HAL_LINKDMA(&uart_handler_dma->handler, hdmarx, uart_handler_dma->dma_rx);

  // Enable interrupts
  HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, UART_DMA_RX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_RX_IRQ_SUB_PRIORITY);
  HAL_NVIC_SetPriority(DMA1_Stream6_IRQn, UART_DMA_TX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_TX_IRQ_SUB_PRIORITY);
  HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
  HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);

  return UART_Common_Init(uart_handler_dma, GPIO_PIN_2 | GPIO_PIN_3,
                          GPIO_AF7_USART2);
}

static int USART6_Init(struct UART_HandlerDMA *uart_handler_dma) {
  __HAL_RCC_USART6_CLK_ENABLE();

  return UART_Common_Init(uart_handler_dma, GPIO_PIN_11 | GPIO_PIN_12,
                          GPIO_AF8_USART6);
}

// Return 1 on success,
// 0 on initialization failure,
// -1 on undefined uart channel.
static int UART_Handler_Init(uart_channel_t channel) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return -1;

  USART_TypeDef *usart = uart_handler_dma->usart;
  if (usart == USART1) return USART1_Init(uart_handler_dma);
  if (usart == USART2) return USART2_Init(uart_handler_dma);
  if (usart == USART6) return USART6_Init(uart_handler_dma);
  return -1;
}

int pUART_Init(void) {
  return UART_Handler_Init(UART_CHANNEL_USER) == 1 &&
         UART_Handler_Init(UART_CHANNEL_FILE) == 1;
}

uint32_t pUART_Send(uart_channel_t channel, const uint8_t *data,
                    size_t length) {
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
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
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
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
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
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

uint32_t pUART_Send_DMA(uart_channel_t channel, const uint8_t *buf,
                        size_t size) {
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
  if (handler == 0) return 0;
  if (HAL_UART_Transmit_DMA(handler, buf, size) != HAL_OK) {
    return 0;
  }
  return size;
}

uint32_t pUART_Receive_DMA(uart_channel_t channel, uint8_t *buf, size_t size) {
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
  if (handler == 0) return 0;
  if (HAL_UART_Receive_DMA(handler, buf, size) != HAL_OK) {
    return 0;
  }
  return size;
}

uint32_t pUART_Receive_DMA_ToIdle(uart_channel_t channel, uint8_t *buf,
                                  size_t size) {
  UART_HandleTypeDef *handler = Get_UART_Handle(channel);
  if (handler == 0) return 0;
  if (HAL_UARTEx_ReceiveToIdle_DMA(handler, buf, size) != HAL_OK) {
    return 0;
  }
  return size;
}

// void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) {}

// void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {}

// void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t Size) {}