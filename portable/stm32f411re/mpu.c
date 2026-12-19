#include "mpu.h"
#include "scheduler.h"

extern uint32_t __user_text_start;
extern uint32_t __user_ram_start;

// Convert a byte size to the RASR.SIZE encoding. Sizes that are not a power
// of two are rounded up, so callers must pass MPU-compatible region sizes.
uint32_t pMpu_Size_Field(size_t size) {
  uint32_t field = 0;
  while (((size_t)1u << (field + 1u)) < size) field++;
  return field;
}

void Mpu_Set_Monolithic_Kernel_Region(void) {
  // Kernel text and RAM are static regions, so the task regions stay unused.
  Mpu_Set_Region(MPU_REGION_TASK_TEXT, 0u, 0u);
  Mpu_Set_Region(MPU_REGION_TASK_DATA, 0u, 0u);
}

void Mpu_Set_Monolithic_User_Region(void) {
  // No dedicated region: map the monolithic user image (128 KiB) and the
  // static user RAM region (the top three 8 KiB subregions stay unmapped for
  // loadable slots, see MPU_USER_RAM_SRD).
  Mpu_Set_Region(MPU_REGION_TASK_TEXT, (uint32_t)&__user_text_start,
                 MPU_USER_TEXT_RASR);
  Mpu_Set_Region(MPU_REGION_TASK_DATA, (uint32_t)&__user_ram_start,
                 MPU_USER_RAM_RASR);
}

void Mpu_Set_Loadable_Region(uint32_t *text_region_base,
                             size_t text_region_size_field,
                             uint32_t *data_region_base,
                             size_t data_region_size_field,
                             enum task_privilege privilege) {
  uint32_t text_rasr = MPU_RASR_VALUE(
      text_region_size_field,
      privilege == T_USER ? MPU_AP_PRIV_RO_URO : MPU_AP_PRIV_RO, 0u);
  Mpu_Set_Region(MPU_REGION_TASK_TEXT, (uint32_t)text_region_base, text_rasr);

  uint32_t data_rasr = MPU_RASR_VALUE(
      data_region_size_field,
      privilege == T_USER ? MPU_AP_FULL_ACCESS : MPU_AP_PRIV_RW, 1u);
  Mpu_Set_Region(MPU_REGION_TASK_DATA, (uint32_t)data_region_base, data_rasr);
}

pMpu_Region_State_t pMpu_Open_User_RAM(void) {
  MPU->RNR = MPU_REGION_TASK_DATA;
  pMpu_Region_State_t state = {.base = MPU->RBAR & MPU_RBAR_ADDR_Msk,
                               .size = MPU->RASR};
  Mpu_Set_Region(MPU_REGION_TASK_DATA, (uint32_t)&__user_ram_start,
                 MPU_USER_RAM_PRIV_RASR);
  __DSB();
  __ISB();
  return state;
}

void pMpu_Close_User_RAM(pMpu_Region_State_t state) {
  Mpu_Set_Region(MPU_REGION_TASK_DATA, state.base, state.size);
  __DSB();
  __ISB();
}
