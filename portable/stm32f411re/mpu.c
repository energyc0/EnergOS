#include "mpu.h"
#include "scheduler.h"
#include "stm32f411xe.h"

static inline void Mpu_Set_Region(uint32_t number, uint32_t base,
                                  uint32_t rasr) {
  MPU->RNR = number;
  MPU->RASR = 0;
  MPU->RBAR = base & MPU_RBAR_ADDR_Msk;
  MPU->RASR = rasr;
}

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
#define MPU_AP_PRIV_RW_USER_RO 2u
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

extern uint32_t __user_text_start, __user_ram_start;

mpu_config_t pMpu_Open_Data(const mpu_config_t *data) {
  MPU->RNR = MPU_REGION_TASK_DATA;
  mpu_config_t saved = {MPU->RBAR & MPU_RBAR_ADDR_Msk, MPU->RASR};
  pMpu_Enable_Region(MPU_REGION_TASK_DATA, data);
  __DSB();
  __ISB();
  return saved;
}

mpu_config_t pMpu_Open_User_RAM(void) {
  const mpu_config_t ram = {(uintptr_t)&__user_ram_start,
                            MPU_USER_RAM_PRIV_RASR};
  return pMpu_Open_Data(&ram);
}

void pMpu_Close_User_RAM(mpu_config_t state) {
  pMpu_Enable_Region(MPU_REGION_TASK_DATA, &state);
  __DSB();
  __ISB();
}

void pMpu_Enable_Region(unsigned number, const mpu_config_t *conf) {
  Mpu_Set_Region(number, conf->base, conf->rasr);
}

eos_err_code_t pMpu_Set_Region(mpu_config_t *conf, const region_t *region,
                               mpu_access_t access) {
  if (!conf || !region || region->size < 32u ||
      region->size - 1u > UINTPTR_MAX - region->base)
    return EOS_ERR_INVALID_ARGUMENT;

  uint32_t ap;
  uint32_t xn;
  switch (access) {
    case MPU_ACC_NONE:
      ap = MPU_AP_NO_ACCESS;
      xn = 1u;
      break;
    case MPU_ACC_PRIV_RO:
    case MPU_ACC_PRIV_RO_X:
      ap = MPU_AP_PRIV_RO;
      xn = access == MPU_ACC_PRIV_RO;
      break;
    case MPU_ACC_PRIV_RW:
    case MPU_ACC_PRIV_RW_X:
      ap = MPU_AP_PRIV_RW;
      xn = access == MPU_ACC_PRIV_RW;
      break;
    case MPU_ACC_PRIV_RW_USER_RO:
    case MPU_ACC_PRIV_RW_USER_RO_X:
      ap = MPU_AP_PRIV_RW_USER_RO;
      xn = access == MPU_ACC_PRIV_RW_USER_RO;
      break;
    case MPU_ACC_FULL_RO:
    case MPU_ACC_FULL_RO_X:
      ap = MPU_AP_PRIV_RO_URO;
      xn = access == MPU_ACC_FULL_RO;
      break;
    case MPU_ACC_FULL_RW:
    case MPU_ACC_FULL_RW_X:
      ap = MPU_AP_FULL_ACCESS;
      xn = access == MPU_ACC_FULL_RW;
      break;
    default:
      return EOS_ERR_INVALID_ARGUMENT;
  }

  // Try aligned power-of-two regions, then exact runs of subregions.
  for (uint32_t field = 4; field < 31; ++field) {
    size_t span = (size_t)1u << (field + 1u);
    uintptr_t base = region->base & ~(span - 1u);
    size_t offset = region->base - base;
    if (region->size > span - offset) continue;

    uint32_t srd = 0;
    if (span != region->size) {
      size_t step = span >> 3;
      if (span < 256u || ((offset | region->size) & (step - 1u))) continue;
      unsigned first = offset >> (field - 2u);
      unsigned count = region->size >> (field - 2u);
      srd = 0xffu ^ (((1u << count) - 1u) << first);
    }
    *conf = (mpu_config_t){base, MPU_RASR_VALUE_SRD(field, ap, xn, srd)};
    return EOS_ERR_OK;
  }
  return EOS_ERR_INVALID_ARGUMENT;
}

void pMpu_Startup_Regions(void) {
  extern uint32_t __boot_text_start, __kernel_text_start, __kernel_ram_start;
  extern uint32_t __periph_start, __shared_text_start;
  // Static regions: boot area, kernel text/RAM, the peripheral space and the
  // shared public user API. Task text/data/guard regions are installed on
  // every context switch.
  Mpu_Set_Region(MPU_REGION_BOOT, (uint32_t)&__boot_text_start, MPU_BOOT_RASR);
  Mpu_Set_Region(MPU_REGION_KERNEL_TEXT, (uint32_t)&__kernel_text_start,
                 MPU_KERNEL_TEXT_RASR);
  Mpu_Set_Region(MPU_REGION_KERNEL_RAM, (uint32_t)&__kernel_ram_start,
                 MPU_KERNEL_RAM_RASR);
  Mpu_Set_Region(MPU_REGION_PERIPH, (uint32_t)&__periph_start, MPU_PERIPH_RASR);
  Mpu_Set_Region(MPU_REGION_SHARED, (uint32_t)&__shared_text_start,
                 MPU_SHARED_TEXT_RASR);

  // The scheduler installs the first task configuration.
  Mpu_Set_Region(MPU_REGION_TASK_TEXT, 0u, 0u);
  Mpu_Set_Region(MPU_REGION_TASK_DATA, 0u, 0u);
  Mpu_Set_Region(MPU_REGION_GUARD, 0u, 0u);
}

void pMpu_Apply(const mpu_config_t *text, const mpu_config_t *data,
                const mpu_config_t *guard) {
  pMpu_Enable_Region(MPU_REGION_TASK_TEXT, text);
  pMpu_Enable_Region(MPU_REGION_TASK_DATA, data);
  pMpu_Enable_Region(MPU_REGION_GUARD, guard);
  __DSB();
  __ISB();
}

mpu_regions_t pMpu_Builtin_Regions(enum task_privilege privilege) {
  extern uint32_t __kernel_text_start, __kernel_text_end;
  extern uint32_t __kernel_ram_start, __kernel_ram_end;
  extern uint32_t __user_text_end, __user_slot0_ram_start;
  int kernel = privilege == T_KERNEL;
  uintptr_t text =
      (uintptr_t)(kernel ? &__kernel_text_start : &__user_text_start);
  uintptr_t text_end =
      (uintptr_t)(kernel ? &__kernel_text_end : &__user_text_end);
  uintptr_t data =
      (uintptr_t)(kernel ? &__kernel_ram_start : &__user_ram_start);
  uintptr_t data_end =
      (uintptr_t)(kernel ? &__kernel_ram_end : &__user_slot0_ram_start);
  return (mpu_regions_t){
      .text = {text, text_end - text},
      .data = {data, data_end - data},
  };
}

int pMpu_Is_Slot_Address(uintptr_t address) {
  extern uint32_t __user_load_text_start, __user_load_text_end;
  return address >= (uintptr_t)&__user_load_text_start &&
         address < (uintptr_t)&__user_load_text_end;
}
