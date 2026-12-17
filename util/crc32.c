#include "crc32.h"
#include <stdint.h>

// CRC-32-IEEE 802.3
#define POLYNOM (0xEDB88320u)

static uint32_t crc_table[UINT8_MAX + 1];
uint8_t is_initailized_table = 0;

uint32_t CRC32(const uint8_t* data, size_t length) {
  uint32_t crc = UINT32_MAX;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (uint32_t bit = 0; bit < 8; ++bit) {
      crc = (crc & 1u) ? ((crc >> 1) ^ POLYNOM) : (crc >> 1);
    }
  }
  return crc ^ UINT32_MAX;
}

void CRC32_Init_Table(void) {
  if (is_initailized_table) return;
  for (uint32_t i = 0; i < 256; i++) {
    uint32_t crc = i;
    for (int b = 0; b < 8; b++) {
      crc = (crc & 1u) ? ((crc >> 1) ^ POLYNOM) : (crc >> 1);
    }
    crc_table[i] = crc;
  }
  is_initailized_table = 1;
}

// Must be called before CRC32_Init_Table(). Using precomputed values.
uint32_t CRC32_Lookup(const uint8_t* data, size_t length) {
  if (!is_initailized_table) CRC32_Init_Table();

  uint32_t crc = UINT32_MAX;
  for (uint16_t i = 0; i < length; i++) {
    crc = (crc >> 8) ^ crc_table[(crc ^ data[i]) & 0xFFu];
  }
  return crc ^ UINT32_MAX;
}
