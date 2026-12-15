#ifndef PORTABLE_UART_H
#define PORTABLE_UART_H

#include <stddef.h>
#include <stdint.h>
#include "kernel/sync.h"
#include "kernel/typedefs.h"

/*
 All the functions in the header are priviliged.
*/

typedef enum uart_channel {
  UART_CHANNEL_USER = 0,
  UART_CHANNEL_FILE = 1,
  UART_CHANNEL_COUNT = 2,
} uart_channel_t;

// Send a byte buffer. Returns the number of bytes sent or an eos_err_code_t
// converted to uint32_t on failure.
uint32_t pUART_Send(uart_channel_t channel, const uint8_t *data, size_t length);

// Send a string to UART, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_String(uart_channel_t channel, const uint8_t *str);

// Fault/panic output. It bypasses sem_tx (which may be held by the crashed
// task) and clears the HAL state left by an interrupted transfer.
uint32_t pUART_Send_Emergency(uart_channel_t channel, const uint8_t *data,
                              size_t length);

// Release the TX lock left behind by an interrupted HAL_UART_Transmit().
// Intended for fault handlers: without it the handler cannot print anything
// because the UART still looks busy.
void pUART_Reset_Tx(uart_channel_t channel);

// Send a single byte, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_Byte(uart_channel_t channel, uint8_t byte);

// Read up to size bytes, waiting until data arrives or timeout_ms elapses.
// Returns the number of bytes read, possibly fewer than size.
uint32_t pUART_Receive_Blocking(uart_channel_t channel, uint8_t *buf,
                                size_t size, uint32_t timeout);

// Read up to size bytes; returns total bytes read. The function reads once from
// ring buffer after receive data is signaled.
uint32_t pUART_Receive(uart_channel_t channel, uint8_t *buf, size_t size);

// Send the integer as "0x" followed by eight uppercase hexadecimal digits.
uint32_t pUART_Send_Hex(uart_channel_t channel, uint32_t value);

// Send the integer as a signed decimal string.
uint32_t pUART_Send_Int(uart_channel_t channel, int32_t value);

// DMA calls are asynchronous. Pass a fresh SEMAPHORE_BINARY_INIT() semaphore
// per call. The API takes its initial token before starting; completion gives
// it back. Take it after a successful call to wait.
uint32_t pUART_Send_DMA(uart_channel_t channel, const uint8_t *buf, size_t size,
                        semaphore_binary_t *sem);

// Abort an in-flight TX owned by the dead task and release its resources.
void pUART_Task_Cleanup(uart_channel_t channel, uint32_t tid);

#endif
