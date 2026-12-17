#ifndef PORTABLE_STM32F411RE_MPU_H
#define PORTABLE_STM32F411RE_MPU_H

#include <stddef.h>
#include <stdint.h>

#include "stm32f411xe.h"

// MPU region numbers used by the STM32F411RE port.
#define MPU_REGION_BOOT 0u
#define MPU_REGION_KERNEL_TEXT 1u
#define MPU_REGION_KERNEL_RAM 2u
#define MPU_REGION_USER_RAM 3u
#define MPU_REGION_TASK0 4u
#define MPU_REGION_TASK1 5u
#define MPU_REGION_SHARED 6u
#define MPU_REGION_GUARD 7u

// Values for the RASR.AP field.
#define MPU_AP_NO_ACCESS 0u
#define MPU_AP_PRIV_RW 1u
#define MPU_AP_FULL_ACCESS 3u
#define MPU_AP_PRIV_RO 5u
#define MPU_AP_PRIV_RO_URO 6u

// Values for the RASR.SIZE field: region size is 2^(SIZE + 1) bytes.
#define MPU_RASR_SIZE_16KB 13u
#define MPU_RASR_SIZE_64KB 15u
#define MPU_RASR_SIZE_128KB 16u
#define MPU_RASR_SIZE_256KB 17u

#define MPU_USER_TEXT_LOW_SIZE (128u * 1024u)

#define MPU_RASR_VALUE(size, access, xn)                           \
  (MPU_RASR_ENABLE_Msk | ((uint32_t)(size) << MPU_RASR_SIZE_Pos) | \
   ((uint32_t)(access) << MPU_RASR_AP_Pos) | ((xn) ? MPU_RASR_XN_Msk : 0u))

// Full regions used when a task does not request a dedicated executable
// region.
#define MPU_BOOT_RASR MPU_RASR_VALUE(MPU_RASR_SIZE_16KB, MPU_AP_PRIV_RO, 0u)
#define MPU_KERNEL_TEXT_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RO, 0u)
#define MPU_KERNEL_RAM_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RW, 1u)
#define MPU_USER_RAM_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_FULL_ACCESS, 1u)
#define MPU_USER_TEXT_LOW_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_128KB, MPU_AP_PRIV_RO_URO, 0u)
#define MPU_USER_TEXT_HIGH_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_256KB, MPU_AP_PRIV_RO_URO, 0u)
#define MPU_SHARED_TEXT_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_16KB, MPU_AP_PRIV_RO_URO, 0u)

// Configure a region directly through the MPU registers.
static inline void Mpu_Set_Region(uint32_t number, uint32_t base,
                                  uint32_t rasr) {
  MPU->RBAR = (base & MPU_RBAR_ADDR_Msk) | (number & MPU_RBAR_REGION_Msk) |
              MPU_RBAR_VALID_Msk;
  MPU->RASR = rasr;
}

#endif
