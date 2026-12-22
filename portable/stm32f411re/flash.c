#include "flash.h"
#include "memory_map.h"
#include "stm32f411xe.h"
#include "stm32f4xx_hal_flash.h"
#include "user/typedefs.h"

_Static_assert(
    ENERGOS_USER_SLOTS_COUNT <= LOAD_SLOT_COUNT,
    "ENERGOS_USER_SLOTS_COUNT > LOAD_SLOT_COUNT. Check linker script and "
    "portable/flash.h");

#define FLASH_SECTOR_0 0b0000
#define FLASH_SECTOR_1 0b0001
#define FLASH_SECTOR_2 0b0010
#define FLASH_SECTOR_3 0b0011
#define FLASH_SECTOR_4 0b0100
#define FLASH_SECTOR_5 0b0101
#define FLASH_SECTOR_6 0b0101
#define FLASH_SECTOR_7 0b0110

typedef struct {
  uint32_t base;
  uint32_t sector;
  uint32_t size;
} slot_flash_info_t;

static const slot_flash_info_t slot_flash_info[] = {
    [LOAD_SLOT0] = {ENERGOS_USER0_FLASH_BASE, FLASH_SECTOR_1,
                    ENERGOS_USER0_FLASH_SIZE},
    /* USER1 */
    [LOAD_SLOT1] = {ENERGOS_USER1_FLASH_BASE, FLASH_SECTOR_2,
                    ENERGOS_USER1_FLASH_SIZE},
    /* USER2 */
    [LOAD_SLOT2] = {ENERGOS_USER2_FLASH_BASE, FLASH_SECTOR_3,
                    ENERGOS_USER2_FLASH_SIZE},
    /* USER4 */
    [LOAD_SLOT3] = {ENERGOS_USER4_FLASH_BASE, FLASH_SECTOR_6,
                    ENERGOS_USER4_FLASH_SIZE},
    /* USER5 */
    [LOAD_SLOT4] = {ENERGOS_USER5_FLASH_BASE, FLASH_SECTOR_7,
                    ENERGOS_USER5_FLASH_SIZE},
};

#define FLASH_KEY1 0x45670123U
#define FLASH_KEY2 0xCDEF89ABU

RAMFUNC static inline void Flash_Wait_Busy(void) {
  while (FLASH->SR & FLASH_SR_BSY) {
  }
}

RAMFUNC eos_err_code_t Flash_Erase_From_Ram(user_slot_t slot) {
  if (slot >= ENERGOS_USER_SLOTS_COUNT) return EOS_ERR_EXIST;
  const slot_flash_info_t* info = &slot_flash_info[slot];

  // Unlock FLASH
  FLASH->KEYR = FLASH_KEY1;
  FLASH->KEYR = FLASH_KEY2;

  Flash_Wait_Busy();

  // Clear PSIZE
  FLASH->CR &= CR_PSIZE_MASK;
  // Set PSIZE
  FLASH->CR |= FLASH_PSIZE_BYTE;
  // Clear sector number
  FLASH->CR &= FLASH_CR_SNB_Msk;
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

RAMFUNC eos_err_code_t Flash_Program_From_Ram(user_slot_t slot, size_t offset,
                                              uint8_t* data, size_t size) {
  if (slot >= ENERGOS_USER_SLOTS_COUNT) return EOS_ERR_EXIST;

  if (data == 0 || size == 0) return EOS_ERR_INVALID_ARGUMENT;

  if (((uintptr_t)data & 3U) != 0U || (offset & 3U) != 0U) {
    return EOS_ERR_INVALID_ARGUMENT;
  }

  const slot_flash_info_t* info = &slot_flash_info[slot];
  if (size > info->size || offset >= info->size ||
      (info->size - offset < size)) {
    return EOS_ERR_NO_MEM;
  }

  // Unlock FLASH
  FLASH->KEYR = FLASH_KEY1;
  FLASH->KEYR = FLASH_KEY2;

  Flash_Wait_Busy();

  // Clear PSIZE
  FLASH->CR &= CR_PSIZE_MASK;
  // Set PSIZE 32bits
  FLASH->CR |= FLASH_PSIZE_WORD;
  // Clear sector number
  FLASH->CR &= FLASH_CR_SNB_Msk;
  // Set sector number
  FLASH->CR |= ((info->sector << FLASH_CR_SNB_Pos) & FLASH_CR_SNB_Msk);
  // Program sector
  FLASH->CR |= FLASH_CR_PG;

  uint32_t addr = info->base + offset / 4;
  const uint32_t* src = (const uint32_t*)data;
  size_t words = size / 4U;

  for (size_t i = 0; i < words; i++) {
    Flash_Wait_Busy();

    *(volatile uint32_t*)addr = src[i];

    Flash_Wait_Busy();

    // Check errors
    uint32_t sr = FLASH->SR;
    if (sr & (FLASH_SR_PGSERR | FLASH_SR_PGAERR | FLASH_SR_WRPERR |
              FLASH_SR_OPERR)) {
      FLASH->SR = sr;
      FLASH->CR |= FLASH_CR_LOCK;
      return EOS_ERR_IO;
    }

    addr += 4U;
  }

  // Reset program mode
  FLASH->CR &= ~FLASH_CR_PG;
  // Lock FLASH
  FLASH->CR |= FLASH_CR_LOCK;

  return EOS_ERR_OK;
}

RAMFUNC eos_err_code_t Flash_Reprogram_From_Ram(user_slot_t slot, uint8_t* data,
                                                size_t size) {
  eos_err_code_t ret = Flash_Erase_From_Ram(slot);
  if (ret != EOS_ERR_OK) return ret;
  return Flash_Program_From_Ram(slot, 0, data, size);
}