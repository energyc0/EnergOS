#ifndef PORTABLE_STM32F411RE_MPU_H
#define PORTABLE_STM32F411RE_MPU_H

#include <stddef.h>
#include <stdint.h>

#include "kernel/task.h"
#include "stm32f411xe.h"

// MPU region numbers used by the STM32F411RE port.
// Static regions (always mapped): boot (0), kernel text (1), kernel RAM (2),
// peripherals (3) and the shared public user API (6). Per-task regions are
// installed on every context switch: 4 = task data, 5 = task text and
// 7 = stack guard.
//
// The MPU runs without PRIVDEFENA (HAL_MPU_Enable(MPU_HARDFAULT_NMI)). Every
// access, privileged or unprivileged, must be covered by an enabled region;
// the Private Peripheral Bus is not checked by the MPU. Kernel tasks therefore
// see kernel text/RAM and peripherals, but not user RAM or loadable slots.
// When a kernel task must touch a static user object, region 4 can be used as
// a temporary privileged window (see pMpu_Open_User_RAM()).
#define MPU_REGION_BOOT 0u
#define MPU_REGION_KERNEL_TEXT 1u
#define MPU_REGION_KERNEL_RAM 2u
#define MPU_REGION_PERIPH 3u
// Executable RAM must override the loader's larger XN data region.
#define MPU_REGION_TASK_DATA 4u
#define MPU_REGION_TASK_TEXT 5u
#define MPU_REGION_SHARED 6u
#define MPU_REGION_GUARD 7u

// Values for the RASR.AP field.
#define MPU_AP_NO_ACCESS 0u
#define MPU_AP_PRIV_RW 1u
#define MPU_AP_FULL_ACCESS 3u
#define MPU_AP_PRIV_RO 5u
#define MPU_AP_PRIV_RO_URO 6u

// Values for the RASR.SIZE field: region size is 2^(SIZE + 1) bytes.
#define MPU_RASR_SIZE_8KB 12u
#define MPU_RASR_SIZE_16KB 13u
#define MPU_RASR_SIZE_64KB 15u
#define MPU_RASR_SIZE_128KB 16u
#define MPU_RASR_SIZE_512MB 28u

// Disable the top three 8 KiB subregions of the 64 KiB user RAM region.
#define MPU_USER_RAM_SRD 0xE0u

#define MPU_RASR_VALUE(size, access, xn)                           \
  (MPU_RASR_ENABLE_Msk | ((uint32_t)(size) << MPU_RASR_SIZE_Pos) | \
   ((uint32_t)(access) << MPU_RASR_AP_Pos) | ((xn) ? MPU_RASR_XN_Msk : 0u))

#define MPU_RASR_VALUE_SRD(size, access, xn, srd) \
  (MPU_RASR_VALUE(size, access, xn) | ((uint32_t)(srd) << MPU_RASR_SRD_Pos))

// Full regions used when a task does not request a dedicated executable
// region.
#define MPU_BOOT_RASR MPU_RASR_VALUE(MPU_RASR_SIZE_16KB, MPU_AP_PRIV_RO, 0u)
#define MPU_KERNEL_TEXT_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RO, 0u)
#define MPU_KERNEL_RAM_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RW, 1u)
// Cover the whole 512 MiB peripheral space starting at 0x40000000.
#define MPU_PERIPH_RASR MPU_RASR_VALUE(MPU_RASR_SIZE_512MB, MPU_AP_PRIV_RW, 1u)
// The top three 8 KiB subregions stay unmapped so loadable executables get
// isolated per-task data regions on top of RAM_USER.
#define MPU_USER_RAM_RASR                                        \
  MPU_RASR_VALUE_SRD(MPU_RASR_SIZE_64KB, MPU_AP_FULL_ACCESS, 1u, \
                     MPU_USER_RAM_SRD)
// Privileged-only temporary view of static user RAM for kernel tasks that
// initialize user stacks or inspect user wait queues.
#define MPU_USER_RAM_PRIV_RASR \
  MPU_RASR_VALUE_SRD(MPU_RASR_SIZE_64KB, MPU_AP_PRIV_RW, 1u, MPU_USER_RAM_SRD)
// Monolithic user programs occupy one 128 KiB flash region. The remaining
// 256 KiB of the original user flash area is reserved for loadable slots.
#define MPU_USER_TEXT_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_128KB, MPU_AP_PRIV_RO_URO, 0u)
#define MPU_SHARED_TEXT_RASR \
  MPU_RASR_VALUE(MPU_RASR_SIZE_16KB, MPU_AP_PRIV_RO_URO, 0u)

// Configure a region directly through the MPU registers.
// Used only in portable/ directory.
static inline void Mpu_Set_Region(uint32_t number, uint32_t base,
                                  uint32_t rasr) {
  MPU->RBAR = (base & MPU_RBAR_ADDR_Msk) | (number & MPU_RBAR_REGION_Msk) |
              MPU_RBAR_VALID_Msk;
  MPU->RASR = rasr;
}

void Mpu_Set_Monolithic_Kernel_Region(void);

void Mpu_Set_Monolithic_User_Region(void);
// All values must not be 0.
void Mpu_Set_Loadable_Region(uint32_t *text_region_base,
                             size_t text_region_size_field,
                             uint32_t *data_region_base,
                             size_t data_region_size_field,
                             enum task_privilege privilege);

#endif
