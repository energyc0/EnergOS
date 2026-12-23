#ifndef EXECUTABLE_H
#define EXECUTABLE_H

#include <stdint.h>
#include "flash.h"
#include "user/typedefs.h"

#define EXECUTABLE_MAGIC_NUMBER 0xB0BED123

typedef uint16_t enx_flags_t;

// Otherwise execute in Flash
#define ENX_FL_RAM ((enx_flags_t)0x01)
// Otherwise execute in USER mode
#define ENX_FL_KERNEL ((enx_flags_t)0x02)

#define ENX_FL_MASK ((enx_flags_t)0x3)

/* EnergOS executable  (.enx)*/
struct enx_header {
  uint32_t magic_number;
  uint16_t abi_version;
  enx_flags_t flags;

  // .text and .rodata are loaded in FLASH - have the same entry and size
  // text_entry is address for loading .text and .rodata into FLASH memory.
  uint32_t text_entry;
  uint32_t text_size;

  // data_entry - is address for .data, .bss and stack.
  // Configure MPU region for using them as a continuous region array of data.
  // In memory layout:
  //  1. data
  //  2. bss
  //  3. stack
  uint32_t data_entry;
  uint32_t data_size;
  uint32_t bss_size;
  uint32_t stack_size;

  // total amount for .text, .rodata and .data + header size
  // total file size
  uint32_t image_size;
  // CRC32 for the data and the header without crc32 field.
  // Use CRC-32-IEEE 802.3. Example in util/crc32.c.
  // Must always be the last header's member
  uint32_t crc32;
} __attribute__((packed));

// The code is executed in privileged space.
eos_err_code_t ENX_Load(int fd, user_slot_t slot);

eos_err_code_t ENX_Load_Async(int fd, user_slot_t slot, tid_t *tid);

#endif