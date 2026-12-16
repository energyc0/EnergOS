#include "uart.h"

#include <stddef.h>
#include <stdint.h>

#include "kassert.h"
#include "kernel_config.h"
#include "kernel/task.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal.h"
#include "stm32f4xx_hal_cortex.h"
#include "stm32f4xx_hal_def.h"
#include "stm32f4xx_hal_dma.h"
#include "stm32f4xx_hal_rcc.h"
#include "stm32f4xx_hal_uart.h"
#include "stm32f4xx_hal_usart.h"
#include "sync.h"
#include "portable/irq.h"
#include "util/ring_buffer.h"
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

#define RECEIVE_EVENT_BIT 0x1

struct UART_HandlerDMA {
  UART_HandleTypeDef handler;

  /* RX */
  DMA_HandleTypeDef dma_rx;
  ring_buffer_t rx_ring_buffer;
  uint8_t rx_ring_storage[UART_RX_RING_BUFFER_SIZE];
  uint8_t rx_dma_buffer[UART_RX_DMA_BUFFER_SIZE];
  size_t rx_dma_position;
  // mutex to access UART module for reading
  mutex_t rx_mutex;
  // semaphore for a task waiting input
  event_t receive_event;

  /* TX */
  DMA_HandleTypeDef dma_tx;
  uint32_t tx_owner_tid;
  // semaphore to access UART module for writing
  semaphore_binary_t sem_tx;
  semaphore_binary_t *callee_sem_tx;
  const uint8_t *tx_buf;
  size_t tx_buf_size;

  USART_TypeDef *const usart;
};

static struct UART_HandlerDMA channel_to_handler[UART_CHANNEL_COUNT] = {
    [UART_CHANNEL_USER] = {.usart = USART_USER,
                           .sem_tx = SEMAPHORE_BINARY_INIT(),
                           .rx_mutex = {MUTEX_INIT()}},
    [UART_CHANNEL_FILE] = {.usart = USART_FILE,
                           .sem_tx = SEMAPHORE_BINARY_INIT(),
                           .rx_mutex = {MUTEX_INIT()}}};

// Return UART handler or NULL on error
static struct UART_HandlerDMA *Get_UART_Handler_DMA(uart_channel_t channel) {
  if ((unsigned)channel >= UART_CHANNEL_COUNT) return 0;
  return &channel_to_handler[channel];
}

static struct UART_HandlerDMA *Get_UART_Handler_DMA_From_HUART(
    UART_HandleTypeDef *huart) {
  if (huart->Instance == USART_USER)
    return &channel_to_handler[UART_CHANNEL_USER];
  if (huart->Instance == USART_FILE)
    return &channel_to_handler[UART_CHANNEL_FILE];
  return 0;
}

#define UART_DMA_IRQ(_stream, _ch, _dir)                     \
  void _stream##_IRQHandler(void) {                          \
    HAL_DMA_IRQHandler(&channel_to_handler[_ch].dma_##_dir); \
  }

UART_DMA_IRQ(DMA2_Stream2, UART_CHANNEL_FILE, rx)
UART_DMA_IRQ(DMA2_Stream7, UART_CHANNEL_FILE, tx)
UART_DMA_IRQ(DMA1_Stream5, UART_CHANNEL_USER, rx)
UART_DMA_IRQ(DMA1_Stream6, UART_CHANNEL_USER, tx)

void USART1_IRQHandler(void) {
  HAL_UART_IRQHandler(&channel_to_handler[UART_CHANNEL_FILE].handler);
}

void USART2_IRQHandler(void) {
  HAL_UART_IRQHandler(&channel_to_handler[UART_CHANNEL_USER].handler);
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

static int UART_Start_Rx_DMA(struct UART_HandlerDMA *uart_handler_dma) {
  uart_handler_dma->rx_dma_position = 0;
  return HAL_UARTEx_ReceiveToIdle_DMA(
             &uart_handler_dma->handler, uart_handler_dma->rx_dma_buffer,
             sizeof(uart_handler_dma->rx_dma_buffer)) == HAL_OK;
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
  HAL_NVIC_SetPriority(USART1_IRQn, UART_DMA_TX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_TX_IRQ_SUB_PRIORITY);
  HAL_NVIC_EnableIRQ(DMA2_Stream2_IRQn);
  HAL_NVIC_EnableIRQ(DMA2_Stream7_IRQn);
  HAL_NVIC_EnableIRQ(USART1_IRQn);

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
  HAL_NVIC_SetPriority(USART2_IRQn, UART_DMA_TX_IRQ_PREEMPT_PRIORITY,
                       UART_DMA_TX_IRQ_SUB_PRIORITY);
  HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
  HAL_NVIC_EnableIRQ(DMA1_Stream6_IRQn);
  HAL_NVIC_EnableIRQ(USART2_IRQn);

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

  if (Ring_Buffer_Init(&uart_handler_dma->rx_ring_buffer,
                       uart_handler_dma->rx_ring_storage,
                       sizeof(uart_handler_dma->rx_ring_storage)) != 0) {
    return 0;
  }

  USART_TypeDef *usart = uart_handler_dma->usart;
  int initialized;
  if (usart == USART1) {
    initialized = USART1_Init(uart_handler_dma);
  } else if (usart == USART2) {
    initialized = USART2_Init(uart_handler_dma);
  } else if (usart == USART6) {
    initialized = USART6_Init(uart_handler_dma);
  } else {
    return -1;
  }
  if (!initialized) return initialized;
  return UART_Start_Rx_DMA(uart_handler_dma);
}

int pUART_Init(void) {
  return UART_Handler_Init(UART_CHANNEL_USER) == 1 &&
         UART_Handler_Init(UART_CHANNEL_FILE) == 1;
}

void pUART_Reset_Tx(uart_channel_t channel) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return;

  // A fault can interrupt HAL_UART_Transmit() after it has taken the lock and
  // marked the handler busy. Fault handlers still need to report something.
  uart_handler_dma->handler.gState = HAL_UART_STATE_READY;
  uart_handler_dma->handler.Lock = HAL_UNLOCKED;
}

uint32_t pUART_Send(uart_channel_t channel, const uint8_t *data,
                    size_t length) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return 0;
  UART_HandleTypeDef *handler = &uart_handler_dma->handler;
  if (length == 0) return 0;
  if (data == NULL) return 0;

  Kernel_Semaphore_Binary_Take(&uart_handler_dma->sem_tx);
  task_t *owner = Get_Current_Task();
  if (owner != 0) uart_handler_dma->tx_owner_tid = owner->tid;

  uint32_t result = 0;
  size_t sent = 0;
  while (sent < length) {
    size_t remaining = length - sent;
    uint16_t chunk_size =
        remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
    HAL_StatusTypeDef status = HAL_UART_Transmit(
        handler, (uint8_t *)&data[sent], chunk_size, HAL_MAX_DELAY);
    if (status == HAL_BUSY) {
      result = sent == 0 ? UINT32_MAX : (uint32_t)sent;
      break;
    }
    if (status != HAL_OK) {
      result = (uint32_t)sent;
      break;
    }
    sent += chunk_size;
    result = (uint32_t)sent;
  }

  if (owner != 0 && uart_handler_dma->tx_owner_tid == owner->tid)
    uart_handler_dma->tx_owner_tid = 0;
  Kernel_Semaphore_Binary_Give(&uart_handler_dma->sem_tx);
  return result;
}

// Fault/panic output. It never takes sem_tx: it may be held by the task that
// crashed. The HAL state left by an interrupted transfer is cleared so the
// message can still be printed.
uint32_t pUART_Send_Emergency(uart_channel_t channel, const uint8_t *data,
                              size_t length) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return 0;
  if (length == 0) return 0;
  if (data == NULL) return 0;

  pUART_Reset_Tx(channel);

  uint32_t result = 0;
  size_t sent = 0;
  while (sent < length) {
    size_t remaining = length - sent;
    uint16_t chunk_size =
        remaining > UINT16_MAX ? UINT16_MAX : (uint16_t)remaining;
    if (HAL_UART_Transmit(&uart_handler_dma->handler, (uint8_t *)&data[sent],
                          chunk_size, HAL_MAX_DELAY) != HAL_OK) {
      result = (uint32_t)sent;
      break;
    }
    sent += chunk_size;
    result = (uint32_t)sent;
  }

  return result;
}

uint32_t pUART_Send_Byte(uart_channel_t channel, uint8_t byte) {
  return pUART_Send(channel, &byte, 1);
}

uint32_t pUART_Send_String(uart_channel_t channel, const uint8_t *str) {
  if (str == NULL) return 0;
  return pUART_Send(channel, str, strlen((const char *)str));
}

uint32_t pUART_Receive_Blocking(uart_channel_t channel, uint8_t *buf,
                                size_t size, uint32_t timeout) {
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0 || buf == NULL || size == 0) return 0;

  Kernel_Mutex_Lock(&uart_handler_dma->rx_mutex);

  size_t bytes_read = 0;
  uint32_t start_tick = HAL_GetTick();

  while (HAL_GetTick() - start_tick < timeout) {
    Kernel_Event_Wait(&uart_handler_dma->receive_event, RECEIVE_EVENT_BIT,
                      EVENT_FLAG_CLEAR_WAKE);
    size_t received = Ring_Buffer_Read(&uart_handler_dma->rx_ring_buffer,
                                       buf + bytes_read, size - bytes_read);
    bytes_read += received;
    if (bytes_read >= size) break;
  }

  if (Ring_Buffer_Size(&uart_handler_dma->rx_ring_buffer) > 0)
    Kernel_Event_Signal(&uart_handler_dma->receive_event, RECEIVE_EVENT_BIT,
                        EVENT_SIGNAL_FLAG_WAKE_ONE);
  Kernel_Mutex_Unlock(&uart_handler_dma->rx_mutex);
  return bytes_read;
}

uint32_t pUART_Receive(uart_channel_t channel, uint8_t *buf, size_t size) {
  /* The DMA has started working in circular mode */
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0 || buf == NULL || size == 0) return 0;

  Kernel_Mutex_Lock(&uart_handler_dma->rx_mutex);
  Kernel_Event_Wait(&uart_handler_dma->receive_event, RECEIVE_EVENT_BIT,
                    EVENT_FLAG_CLEAR_WAKE);

  size_t ret = Ring_Buffer_Read(&uart_handler_dma->rx_ring_buffer, buf, size);

  if (Ring_Buffer_Size(&uart_handler_dma->rx_ring_buffer) > 0)
    Kernel_Event_Signal(&uart_handler_dma->receive_event, RECEIVE_EVENT_BIT,
                        EVENT_SIGNAL_FLAG_WAKE_ONE);

  Kernel_Mutex_Unlock(&uart_handler_dma->rx_mutex);
  return ret;
}

uint32_t pUART_Send_Hex(uart_channel_t channel, uint32_t value) {
  char buffer[HEX_BUFFER_SIZE];
  size_t size = itox(value, buffer, sizeof(buffer));
  return pUART_Send(channel, (const uint8_t *)buffer, size);
}

uint32_t pUART_Send_Int(uart_channel_t channel, int32_t value) {
  char buffer[INT_BUFFER_SIZE];
  size_t size = itoa(value, buffer, sizeof(buffer));
  return pUART_Send(channel, (const uint8_t *)buffer, size);
}

uint32_t pUART_Send_DMA(uart_channel_t channel, const uint8_t *buf, size_t size,
                        semaphore_binary_t *sem) {
  if (sem == 0 || buf == 0 || size == 0 || size > UINT16_MAX) return 0;
  struct UART_HandlerDMA *uart_handler_dma = Get_UART_Handler_DMA(channel);
  if (uart_handler_dma == 0) return 0;

  Kernel_Semaphore_Binary_Take(&uart_handler_dma->sem_tx);
  task_t *owner = Get_Current_Task();
  if (owner != 0) uart_handler_dma->tx_owner_tid = owner->tid;
  Kernel_Semaphore_Binary_Take(sem);
  uart_handler_dma->tx_buf = buf;
  uart_handler_dma->tx_buf_size = size;
  uart_handler_dma->callee_sem_tx = sem;

  if (HAL_UART_Transmit_DMA(&uart_handler_dma->handler, buf, size) != HAL_OK) {
    uart_handler_dma->callee_sem_tx = 0;
    uart_handler_dma->tx_buf = 0;
    uart_handler_dma->tx_buf_size = 0;
    uart_handler_dma->tx_owner_tid = 0;
    Kernel_Semaphore_Binary_Give(sem);
    Kernel_Semaphore_Binary_Give(&uart_handler_dma->sem_tx);
    return 0;
  }

  return size;
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart) {
  struct UART_HandlerDMA *uart_handler_dma =
      Get_UART_Handler_DMA_From_HUART(huart);
  kassert(uart_handler_dma && "UART_HandlerDMA is NULL in callback");
  kassert(uart_handler_dma->callee_sem_tx);

  Kernel_Semaphore_Binary_Give(uart_handler_dma->callee_sem_tx);
  Kernel_Semaphore_Binary_Give(&uart_handler_dma->sem_tx);

  uart_handler_dma->callee_sem_tx = 0;
  uart_handler_dma->tx_buf = 0;
  uart_handler_dma->tx_buf_size = 0;
  uart_handler_dma->tx_owner_tid = 0;
}

static void UART_Recover_Rx(struct UART_HandlerDMA *uart_handler_dma) {
  HAL_UART_AbortReceive(&uart_handler_dma->handler);

  /*
    PE (Parity error), FE (Framing error), NE (Noise error), ORE (Overrun
    error) and IDLE (Idle line detected) flags are cleared by software
    sequence: a read operation to USART_SR register followed by a read
    operation to USART_DR register.
  */
  volatile uint32_t temp;
  temp = uart_handler_dma->usart->SR;
  temp = uart_handler_dma->usart->DR;
  (void)temp;

  uart_handler_dma->handler.ErrorCode = HAL_UART_ERROR_NONE;
  uart_handler_dma->handler.gState = HAL_UART_STATE_READY;
  kassert(UART_Start_Rx_DMA(uart_handler_dma));
}

static void UART_Recover_Tx(struct UART_HandlerDMA *uart_handler_dma) {
  HAL_UART_AbortTransmit(&uart_handler_dma->handler);

  /*
    Need to handle correctly
  */
  kassert(uart_handler_dma->callee_sem_tx);
  Kernel_Semaphore_Binary_Give(uart_handler_dma->callee_sem_tx);
  Kernel_Semaphore_Binary_Give(&uart_handler_dma->sem_tx);
  uart_handler_dma->callee_sem_tx = 0;
  uart_handler_dma->tx_buf = 0;
  uart_handler_dma->tx_buf_size = 0;
  uart_handler_dma->tx_owner_tid = 0;
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart) {
  struct UART_HandlerDMA *uart_handler_dma =
      Get_UART_Handler_DMA_From_HUART(huart);
  kassert(uart_handler_dma && "UART_HandlerDMA is NULL in callback");
  if (huart->ErrorCode & (HAL_UART_ERROR_ORE | HAL_UART_ERROR_PE |
                          HAL_UART_ERROR_FE | HAL_UART_ERROR_NE) ||
      ((huart->ErrorCode & HAL_UART_ERROR_DMA) &&
       uart_handler_dma->dma_rx.State == HAL_DMA_STATE_ERROR)) {
    UART_Recover_Rx(uart_handler_dma);
  }
  if ((huart->ErrorCode & HAL_UART_ERROR_DMA) &&
      uart_handler_dma->dma_tx.State == HAL_DMA_STATE_ERROR) {
    UART_Recover_Tx(uart_handler_dma);
  }
}

static void UART_Store_Rx_DMA_Data(struct UART_HandlerDMA *uart_handler_dma,
                                   uint16_t position,
                                   HAL_UART_RxEventTypeTypeDef event_type) {
  size_t stored;
  if (position >= uart_handler_dma->rx_dma_position) {
    // No overflow
    size_t received = position - uart_handler_dma->rx_dma_position;
    stored = Ring_Buffer_Write(
        &uart_handler_dma->rx_ring_buffer,
        uart_handler_dma->rx_dma_buffer + uart_handler_dma->rx_dma_position,
        received);
  } else {
    // Has overflowed
    size_t first_chunk = (sizeof(uart_handler_dma->rx_dma_buffer) -
                          uart_handler_dma->rx_dma_position);
    size_t second_chunk = position;
    stored = Ring_Buffer_Write(
        &uart_handler_dma->rx_ring_buffer,
        uart_handler_dma->rx_dma_buffer + uart_handler_dma->rx_dma_position,
        first_chunk);
    stored += Ring_Buffer_Write(&uart_handler_dma->rx_ring_buffer,
                                uart_handler_dma->rx_dma_buffer, second_chunk);
  }

  uart_handler_dma->rx_dma_position =
      (event_type == HAL_UART_RXEVENT_TC) ? 0 : position;
  if (stored > 0)
    Kernel_Event_Signal(&uart_handler_dma->receive_event, RECEIVE_EVENT_BIT,
                        EVENT_SIGNAL_FLAG_WAKE_ONE);
}
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t size) {
  struct UART_HandlerDMA *uart_handler_dma =
      Get_UART_Handler_DMA_From_HUART(huart);
  kassert(uart_handler_dma != 0);
  UART_Store_Rx_DMA_Data(uart_handler_dma, size,
                         HAL_UARTEx_GetRxEventType(huart));
}

void pUART_Task_Cleanup(uart_channel_t ch, uint32_t tid) {
  struct UART_HandlerDMA *h = Get_UART_Handler_DMA(ch);
  if (h == 0) return;
  if (h->tx_owner_tid != tid && h->tx_owner_tid != 0) return;

  HAL_UART_AbortTransmit(&h->handler);

  h->callee_sem_tx = 0;
  h->tx_buf = 0;
  h->tx_buf_size = 0;
  h->tx_owner_tid = 0;

  Kernel_Semaphore_Binary_Give(&h->sem_tx);
}
