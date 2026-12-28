#include "flash.h"
#include "memory_map.h"
#include "stm32f4xx_hal.h"
#include "typedefs.h"
#include "user/typedefs.h"

_Static_assert(
    ENERGOS_USER_SLOTS_COUNT <= LOAD_SLOT_COUNT,
    "ENERGOS_USER_SLOTS_COUNT > LOAD_SLOT_COUNT. Check linker script and "
    "portable/flash.h");

typedef struct {
  mpu_regions_t regions;
  uint32_t sector;
} slot_flash_info_t;

static const slot_flash_info_t slot_flash_info[] __attribute__((
    section(".ramfunc_kernel.rodata"))) = {
    [LOAD_SLOT0] =
        {
            .regions =
                {
                    .text = {ENERGOS_USER0_FLASH_BASE,
                             ENERGOS_USER0_FLASH_SIZE},
                    .data = {ENERGOS_USER0_RAM_BASE, ENERGOS_USER0_RAM_SIZE},
                },
            .sector = FLASH_SECTOR_1,
        },
    [LOAD_SLOT1] =
        {
            .regions =
                {
                    .text = {ENERGOS_USER1_FLASH_BASE,
                             ENERGOS_USER1_FLASH_SIZE},
                    .data = {ENERGOS_USER1_RAM_BASE, ENERGOS_USER1_RAM_SIZE},
                },
            .sector = FLASH_SECTOR_2,
        },
    [LOAD_SLOT2] =
        {
            .regions =
                {
                    .text = {ENERGOS_USER2_FLASH_BASE,
                             ENERGOS_USER2_FLASH_SIZE},
                    .data = {ENERGOS_USER2_RAM_BASE, ENERGOS_USER2_RAM_SIZE},
                },
            .sector = FLASH_SECTOR_3,
        },
};

_Static_assert(sizeof(slot_flash_info) / sizeof(slot_flash_info[0]) ==
                   ENERGOS_USER_SLOTS_COUNT,
               "Slot table must match the memory map");

#ifdef USE_MPU
eos_err_code_t pFlash_Get_Regions(user_slot_t slot, mpu_regions_t *regions) {
  if (!regions || (unsigned)slot >= ENERGOS_USER_SLOTS_COUNT)
    return EOS_ERR_INVALID_ARGUMENT;

  *regions = slot_flash_info[slot].regions;
  return EOS_ERR_OK;
}
#endif

RAMFUNC_KERNEL static inline void Flash_Wait_Busy(void) {
  while (FLASH->SR & FLASH_SR_BSY) {
  }
}

RAMFUNC_KERNEL eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot) {
  if (slot >= ENERGOS_USER_SLOTS_COUNT) return EOS_ERR_EXIST;
  const slot_flash_info_t *info = &slot_flash_info[slot];

  // Unlock FLASH
  FLASH->KEYR = FLASH_KEY1;
  FLASH->KEYR = FLASH_KEY2;

  Flash_Wait_Busy();

  // Clear PSIZE
  FLASH->CR &= ~FLASH_CR_PSIZE_Msk;
  // Set PSIZE
  FLASH->CR |= FLASH_PSIZE_BYTE;
  // Clear sector number
  FLASH->CR &= ~FLASH_CR_SNB_Msk;
  // Set sector number
  FLASH->CR |= ((info->sector << FLASH_CR_SNB_Pos) & FLASH_CR_SNB_Msk);
  // Erase sector
  FLASH->CR |= FLASH_CR_SER;
  // Start
  FLASH->CR |= FLASH_CR_STRT;

  Flash_Wait_Busy();

  // Check errors
  uint32_t sr = FLASH->SR;
  if (sr &
      (FLASH_SR_PGSERR | FLASH_SR_PGAERR | FLASH_SR_WRPERR | FLASH_SR_OPERR)) {
    FLASH->CR &= ~FLASH_CR_SER; /* Reset mode */
    FLASH->SR = sr;             /* Clear flags */
    FLASH->CR |= FLASH_CR_LOCK; /* Lock FLASH */
    return EOS_ERR_IO;
  }

  // Lock FLASH
  FLASH->CR &= ~FLASH_CR_SER;
  FLASH->CR |= FLASH_CR_LOCK;

  return EOS_ERR_OK;
}

RAMFUNC_KERNEL eos_err_code_t Flash_Program_From_Ram(user_slot_t slot,
                                                     size_t offset,
                                                     uint8_t *data,
                                                     size_t size) {
  if (slot >= ENERGOS_USER_SLOTS_COUNT) return EOS_ERR_EXIST;

  if (data == NULL || size == 0) return EOS_ERR_INVALID_ARGUMENT;

  if (((uintptr_t)data & 3U) != 0U || (offset & 3U) != 0U ||
      (size & 3U) != 0U) {
    return EOS_ERR_INVALID_ARGUMENT;
  }

  /*
   * Copy metadata before touching FLASH.
   * Do not read slot_flash_info while FLASH is busy.
   */
  const region_t text = slot_flash_info[slot].regions.text;

  if (offset > text.size || size > text.size - offset) return EOS_ERR_NO_MEM;

  uintptr_t addr = text.base + offset;
  const uint32_t *src = (const uint32_t *)data;
  size_t words = size / 4U;

  /* Unlock FLASH */
  FLASH->KEYR = FLASH_KEY1;
  FLASH->KEYR = FLASH_KEY2;

  Flash_Wait_Busy();

  /* Clear stale error flags */
  FLASH->SR = FLASH_SR_PGSERR | FLASH_SR_PGAERR | FLASH_SR_WRPERR |
              FLASH_SR_OPERR | FLASH_SR_EOP;

  /* Configure programming mode */
  FLASH->CR &= ~(FLASH_CR_PSIZE_Msk | FLASH_CR_SNB_Msk | FLASH_CR_SER);

  FLASH->CR |= FLASH_PSIZE_WORD;
  FLASH->CR |= FLASH_CR_PG;

  for (size_t i = 0; i < words; i++) {
    Flash_Wait_Busy();

    *(volatile uint32_t *)addr = src[i];

    Flash_Wait_Busy();

    uint32_t sr = FLASH->SR;

    if (sr & (FLASH_SR_PGSERR | FLASH_SR_PGAERR | FLASH_SR_WRPERR |
              FLASH_SR_OPERR)) {
      FLASH->CR &= ~FLASH_CR_PG;
      FLASH->SR = sr;
      FLASH->CR |= FLASH_CR_LOCK;

      return EOS_ERR_IO;
    }

    addr += 4U;
  }

  FLASH->CR &= ~FLASH_CR_PG;
  FLASH->CR |= FLASH_CR_LOCK;

  return EOS_ERR_OK;
}

RAMFUNC_KERNEL eos_err_code_t Flash_Reprogram_From_Ram(user_slot_t slot,
                                                       uint8_t *data,
                                                       size_t size) {
  eos_err_code_t ret = Flash_Erase_From_Ram(slot);
  if (ret != EOS_ERR_OK) return ret;
  return Flash_Program_From_Ram(slot, 0, data, size);
}
