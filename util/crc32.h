#ifndef UTIL_CRC32_H
#define UTIL_CRC32_H

#include <stddef.h>
#include <stdint.h>

// Compute CRC-32/ISO-HDLC. data must reference at least length bytes; data may
// be NULL when length is zero.
uint32_t CRC32_Compute(const uint8_t* data, size_t length);

// Use the precomputed lookup table stored in read-only memory.
uint32_t CRC32_Lookup(const uint8_t* data, size_t length);

uint32_t CRC32_Update(uint32_t crc, const uint8_t* data, size_t length);

#endif
