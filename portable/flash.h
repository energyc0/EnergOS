#ifndef FLASH_H
#define FLASH_H

#include <stddef.h>
#include "kernel/typedefs.h"

typedef enum {
  LOAD_SLOT0 = 0,
  LOAD_SLOT1 = 1,
  LOAD_SLOT2 = 2,
  LOAD_SLOT3 = 3,
  LOAD_SLOT4 = 4,
  LOAD_SLOT_COUNT
} user_slot_t;

eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot);
eos_err_code_t Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                      uint8_t* data, size_t size);
eos_err_code_t Flash_Reprogram_From_Ram(user_slot_t slot, uint8_t* data,
                                        size_t size);

#endif