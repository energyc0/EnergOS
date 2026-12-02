#ifndef PORTABLE_UART_H
#define PORTABLE_UART_H

#include <stddef.h>
#include <stdint.h>

// Send a byte buffer. Returns the number of bytes sent; UINT32_MAX indicates
// the UART was busy before any bytes could be sent.
uint32_t pUART_Send(const uint8_t *data, size_t length);

// Send a string to UART, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_String(const uint8_t *str);

// Send a single byte, return number of bytes sent,
// return -1 on busy UART channel
uint32_t pUART_Send_Byte(uint8_t byte);

// Read up to size bytes; returns the count read, possibly fewer than size if
// the receive times out.
uint32_t pUART_Receive(uint8_t *buf, size_t size, uint32_t timeout_ms);

// Send the integer as "0x" followed by eight uppercase hexadecimal digits.
uint32_t pUART_Send_Hex(uint32_t value);

// Send the integer as a signed decimal string.
uint32_t pUART_Send_Int(int32_t value);

#endif
