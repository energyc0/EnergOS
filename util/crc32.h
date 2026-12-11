#ifndef UTIL_CRC32_H
#define UTIL_CRC32_H

#include <stddef.h>
#include <stdint.h>

// Compute CRC-32/ISO-HDLC. data must reference at least length bytes; data may
// be NULL when length is zero.
uint32_t CRC32(const uint8_t* data, size_t length);

// Initialize the CRC32 lookup table.
void CRC32_Init_Table(void);

// Use precomputed values, but need initialization. If not call
// CRC32_Init_Table() first, it will be called before any usage.
uint32_t CRC32_Lookup(const uint8_t* data, size_t length);

#endif
