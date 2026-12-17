#ifndef EXECUTABLE_H
#define EXECUTABLE_H

#include <stdint.h>
#include "fs.h"

#define EXECUTABLE_MAGIC_NUMBER 0xB0BED123

typedef uint16_t enx_flags_t;

// Otherwise execute in Flash
#define ENX_FL_RAM 0x01
// Otherwise execute in USER mode
#define ENX_FL_KERNEL 0x02

/* EnergOS executable  (.enx)*/
struct enx_header {
  uint32_t magic_number;
  uint16_t abi_version;
  enx_flags_t flags;

  uint32_t entry_offset;
  uint32_t text_size;
  uint32_t data_size;
  uint32_t bss_size;
  uint32_t stack_size;

  uint32_t load_addr;
  uint32_t image_size;
  // CRC32 for the data after the header.
  uint32_t crc32;
} __attribute__((packed));

// Return 1 on successful load, 0 on error.
int ENX_Load(struct fs_file* file);

#endif