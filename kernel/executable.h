#ifndef EXECUTABLE_H
#define EXECUTABLE_H

#include <stdint.h>
#include "flash.h"
#include "kernel_config.h"
#include "user/typedefs.h"

#define EXECUTABLE_MAGIC_NUMBER 0xB0BED123

typedef uint16_t enx_flags_t;

// Otherwise execute in Flash
#define ENX_FL_RAM ((enx_flags_t)0x01)
// Otherwise execute in USER mode
#define ENX_FL_KERNEL ((enx_flags_t)0x02)

#define ENX_FL_MASK ((enx_flags_t)0x3)

#define ENX_FILENAME_SIZE SYSCALL_MAX_STRING_SIZE

/* EnergOS executable  (.enx)*/
struct enx_header {
  uint32_t magic_number;
  uint16_t abi_version;
  enx_flags_t flags;

  // .text and .rodata are loaded in FLASH - have the same entry and size
  // text_start is address for loading .text and .rodata into FLASH memory.
  uint32_t text_start;
  uint32_t text_size;

  // data_start - is address for .data, .bss and stack.
  // Configure MPU region for using them as a continuous region array of data.
  // In memory layout:
  //  1. data
  //  2. bss
  //  3. stack
  uint32_t data_start;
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

typedef uint8_t enx_slot_flags_t;

#define ENX_SLOT_FL_BUSY ((enx_slot_flags_t)0x01u)
#define ENX_SLOT_FL_KERNEL ((enx_slot_flags_t)0x02u)

typedef struct {
  task_entry_t entry_address;
  enx_slot_flags_t flags;
#ifdef USE_MPU
  mpu_regions_t regions;
  size_t stack_size;
#endif
} enx_slot_metadata_t;

// Return 1 if it is an entry of a loaded task and initialize metadata,
// else return 0 and initialize metadata to zeros.
// This function is called in privileged space.
int Is_Entry_Address(uintptr_t addr, enx_slot_metadata_t *metadata);

eos_err_code_t ENX_Get_Slot_Metadata(user_slot_t slot,
                                     enx_slot_metadata_t *metadata);

// Create task that loads the given executable(filename) to the given slot.
// After creating the task called Task_Wait().
// All the data passed is copied. You can read the result if EOS_ERR_OK is
// returned.
eos_err_code_t ENX_Start_Loading(const char *filename, user_slot_t slot,
                                 enx_result_t *result);

#endif
