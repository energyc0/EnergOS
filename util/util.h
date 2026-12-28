#ifndef UTIL_H
#define UTIL_H

#include <stddef.h>
#include <stdint.h>

// Convert a signed decimal integer to a string.
// Returns the required length, excluding the null terminator.
// If the destination is too small, the result is truncated and null-terminated.
size_t itoa(int32_t value, char *destination, size_t destination_size);

// Convert an integer to "0x" followed by eight uppercase hexadecimal digits.
// Returns the required length, excluding the null terminator.
// If the destination is too small, the result is truncated and null-terminated.
size_t itox(uint32_t value, char *destination, size_t destination_size);

#define max(a, b) {((a) > (b)) ? (a) : (b)}
#define min(a, b) {((a) < (b)) ? (a) : (b)}

#define BUFLEN(buf) (sizeof(buf) / sizeof(buf[0]))

#define CONTAINER_OF(ptr, type, member) \
  ((type *)((unsigned char *)(ptr) - offsetof(type, member)))

#define INT_BUFFER_SIZE 12
#define HEX_BUFFER_SIZE 11

#endif