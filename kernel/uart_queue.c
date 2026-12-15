#include "uart_queue.h"

#include <stdint.h>

#include "kassert.h"
#include "portable/scheduler.h"
#include "portable/uart.h"
#include "sync.h"
#include "task.h"
#include "user/sync.h"
#include "user/syscall.h"
#include "util/ring_buffer.h"

#define UART_QUEUE_SIZE 256u

__attribute__((
    section(".user_data"))) static uint8_t tx_ring_storage[UART_QUEUE_SIZE];
__attribute__((section(".user_data"))) static ring_buffer_t tx_ring;
__attribute__((section(".user_data"))) static mutex_t tx_producer_mutex =
    MUTEX_INIT();
__attribute__((section(".user_data"))) static mutex_t tx_hardware_mutex =
    MUTEX_INIT();

__attribute__((section(".user_text"))) static size_t Queue_Free(void) {
  return Ring_Buffer_Capacity(&tx_ring) - Ring_Buffer_Size(&tx_ring);
}

__attribute__((section(".user_text"))) static int Queue_Try_Write_Byte(
    uint8_t byte) {
  return Ring_Buffer_Write(&tx_ring, &byte, 1) == 1;
}

// Blocking variant for user-mode callers only. It must never run in handler
// mode: the Yield() syscall would execute an SVC from inside the SVC handler.
__attribute__((section(".user_text"))) static void Queue_Write_Byte(
    uint8_t byte) {
  while (!Queue_Try_Write_Byte(byte)) Yield();
}

__attribute__((section(".user_text"))) static uint32_t Queue_Character(char c) {
  if (c == '\r') return 0;
  if (c == '\n') Queue_Write_Byte('\r');
  Queue_Write_Byte((uint8_t)c);
  return c == '\n' ? 2u : 1u;
}

// Non-blocking variant for kernel-mode callers (for example, the write
// syscall). Returns 1 when the character was queued, 0 when the queue is full.
__attribute__((section(".user_text"))) static int Queue_Try_Character(char c) {
  if (c == '\r') return 1;

  uint32_t required = c == '\n' ? 2u : 1u;
  if (required > Queue_Free()) return 0;

  if (c == '\n') Queue_Write_Byte('\r');
  Queue_Write_Byte((uint8_t)c);
  return 1;
}

// Priviliged task
static void Uart_Queue_Task(void* param) {
  (void)param;

  uint8_t byte;
  int pending = 0;

  while (1) {
    if (!pending) {
      if (Ring_Buffer_Read(&tx_ring, &byte, 1) != 1) {
        pPend_Task_Switch();
        continue;
      }
      pending = 1;
    }

    Kernel_Mutex_Lock(&tx_hardware_mutex);
    uint32_t sent = pUART_Send_Byte(UART_CHANNEL_USER, byte);
    Kernel_Mutex_Unlock(&tx_hardware_mutex);
    if (sent == 1) {
      pending = 0;
    } else {
      pPend_Task_Switch();
    }
  }
}

void Uart_Queue_Init(void) {
  kassert(Ring_Buffer_Init(&tx_ring, tx_ring_storage,
                           sizeof(tx_ring_storage)) == EOS_ERR_OK);
  kassert(Task_Create("UART_Queue", Uart_Queue_Task, 0, T_KERNEL) != 0);
}

__attribute__((section(".user_text"))) size_t
Uart_Queue_Write_Buffer(const void* data, size_t len) {
  if ((data == 0 && len != 0) || len == 0) return 0;

  const uint8_t* bytes = data;
  if (Kernel_Mutex_Lock(&tx_producer_mutex) != S_SUCCESS) return 0;

  size_t written = 0;
  for (; written < len; written++) {
    // This runs inside the write syscall, i.e. in handler mode. Blocking here
    // would require an SVC (Yield), which faults on Cortex-M. Queue as much as
    // fits and report a partial write instead.
    if (!Queue_Try_Character((char)bytes[written])) break;
  }

  Kernel_Mutex_Unlock(&tx_producer_mutex);
  return written;
}

size_t Uart_Write_Direct(const void* data, size_t len) {
  if ((data == 0 && len != 0) || len == 0) return 0;
  if (Kernel_Mutex_Lock(&tx_hardware_mutex) != S_SUCCESS) return 0;

  uint32_t written = pUART_Send(UART_CHANNEL_USER, data, len);
  Kernel_Mutex_Unlock(&tx_hardware_mutex);
  return written == UINT32_MAX ? 0 : written;
}

// Emergency output for fault handlers. It bypasses both the queue and the
// semaphore, because their owners may be the task that just crashed.
size_t Uart_Queue_Emergency_Write(const void* data, size_t len) {
  if ((data == 0 && len != 0) || len == 0) return 0;

  return pUART_Send_Emergency(UART_CHANNEL_USER, data, len);
}

__attribute__((section(".user_text"))) size_t
Uart_Queue_Write(const char* str) {
  if (str == 0) return 0;

  size_t amount = 0;
  Mutex_Lock(&tx_producer_mutex);
  for (uint32_t i = 0; str[i] != '\0'; i++) {
    amount += Queue_Character(str[i]);
  }
  Mutex_Unlock(&tx_producer_mutex);
  return amount;
}

__attribute__((section(".user_text"))) size_t Uart_Queue_Write_Char(char c) {
  Mutex_Lock(&tx_producer_mutex);
  size_t amount = Queue_Character(c);
  Mutex_Unlock(&tx_producer_mutex);
  return amount;
}
