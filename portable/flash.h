#ifndef FLASH_H
#define FLASH_H

#include <stddef.h>
#include "kernel/typedefs.h"

#ifdef USE_MPU
eos_err_code_t pFlash_Get_Regions(user_slot_t slot, mpu_regions_t* regions);
#endif

eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot);
eos_err_code_t Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                      uint8_t* data, size_t size);
eos_err_code_t Flash_Reprogram_From_Ram(user_slot_t slot, uint8_t* data,
                                        size_t size);

#endif
