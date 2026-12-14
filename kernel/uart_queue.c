#include "uart_queue.h"

#include <stdatomic.h>
#include <stdint.h>

#include "kassert.h"
#include "portable/scheduler.h"
#include "portable/uart.h"
#include "sync.h"
#include "task.h"
#include "user/sync.h"
#include "user/syscall.h"

#define UART_QUEUE_SIZE 256u

__attribute__((section(".user_data"))) static uint8_t tx_queue[UART_QUEUE_SIZE];
__attribute__((section(".user_data"))) static _Atomic uint32_t tx_head;
__attribute__((section(".user_data"))) static _Atomic uint32_t tx_tail;
__attribute__((section(".user_data"))) static mutex_t tx_producer_mutex =
    MUTEX_INIT();
__attribute__((section(".user_data"))) static mutex_t tx_hardware_mutex =
    MUTEX_INIT();

__attribute__((section(".user_text"))) static uint32_t Queue_Next(
    uint32_t index) {
  return (index + 1u) % UART_QUEUE_SIZE;
}

__attribute__((section(".user_text"))) static uint32_t Queue_Used(void) {
  uint32_t head = atomic_load_explicit(&tx_head, memory_order_acquire);
  uint32_t tail = atomic_load_explicit(&tx_tail, memory_order_relaxed);
  return (tail + UART_QUEUE_SIZE - head) % UART_QUEUE_SIZE;
}

__attribute__((section(".user_text"))) static int Queue_Try_Write_Byte(
    uint8_t byte) {
  uint32_t tail = atomic_load_explicit(&tx_tail, memory_order_relaxed);
  uint32_t next_tail = Queue_Next(tail);
  if (next_tail == atomic_load_explicit(&tx_head, memory_order_acquire))
    return 0;
  tx_queue[tail] = byte;
  atomic_store_explicit(&tx_tail, next_tail, memory_order_release);
  return 1;
}

// Blocking variant for user-mode callers only. It must never run in handler
// mode: the Yield() syscall would execute an SVC from inside the SVC handler.
__attribute__((section(".user_text"))) static void Queue_Write_Byte(
    uint8_t byte) {
  while (!Queue_Try_Write_Byte(byte)) Yield();
}

static int Queue_Peek_Byte(uint8_t* byte) {
  uint32_t head = atomic_load_explicit(&tx_head, memory_order_relaxed);
  if (head == atomic_load_explicit(&tx_tail, memory_order_acquire)) return 0;
  *byte = tx_queue[head];
  return 1;
}

static void Queue_Consume_Byte(void) {
  uint32_t head = atomic_load_explicit(&tx_head, memory_order_relaxed);
  atomic_store_explicit(&tx_head, Queue_Next(head), memory_order_release);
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
  if (required > UART_QUEUE_SIZE - 1u - Queue_Used()) return 0;

  if (c == '\n') Queue_Write_Byte('\r');
  Queue_Write_Byte((uint8_t)c);
  return 1;
}

// Priviliged task
static void Uart_Queue_Task(void* param) {
  (void)param;

  while (1) {
    uint8_t byte;
    if (!Queue_Peek_Byte(&byte)) {
      pPend_Task_Switch();
      continue;
    }

    Kernel_Mutex_Lock(&tx_hardware_mutex);
    uint32_t sent = pUART_Send_Byte(UART_CHANNEL_USER, byte);
    Kernel_Mutex_Unlock(&tx_hardware_mutex);
    if (sent == 1) {
      Queue_Consume_Byte();
    } else {
      pPend_Task_Switch();
    }
  }
}

void Uart_Queue_Init(void) {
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
