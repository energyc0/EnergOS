#ifndef PORTABLE_UART_H
#define PORTABLE_UART_H

#include <stddef.h>
#include <stdint.h>

typedef enum uart_channel {
  UART_CHANNEL_USER = 0,
  UART_CHANNEL_FILE = 1,
  UART_CHANNEL_COUNT = 2,
} uart_channel_t;

// Send a byte buffer. Returns the number of bytes sent; UINT32_MAX indicates
// the UART was busy before any bytes could be sent.
uint32_t pUART_Send(uart_channel_t channel, const uint8_t *data, size_t length);

// Send a string to UART, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_String(uart_channel_t channel, const uint8_t *str);

// Send a single byte, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_Byte(uart_channel_t channel, uint8_t byte);

// Read up to size bytes; returns the count read, possibly fewer than size if
// the receive times out.
uint32_t pUART_Receive(uart_channel_t channel, uint8_t *buf, size_t size,
                       uint32_t timeout_ms);

// Send the integer as "0x" followed by eight uppercase hexadecimal digits.
uint32_t pUART_Send_Hex(uart_channel_t channel, uint32_t value);

// Send the integer as a signed decimal string.
uint32_t pUART_Send_Int(uart_channel_t channel, int32_t value);

uint32_t pUART_Send_DMA(uart_channel_t channel, const uint8_t *buf,
                        size_t size);

uint32_t pUART_Receive_DMA(uart_channel_t channel, uint8_t *buf, size_t size);

uint32_t pUART_Receive_DMA_ToIdle(uart_channel_t channel, uint8_t *buf,
                                  size_t size);

#endif
