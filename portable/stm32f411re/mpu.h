#ifndef PORTABLE_STM32F411RE_MPU_H
#define PORTABLE_STM32F411RE_MPU_H

#include "kernel_config.h"

#ifdef USE_MPU

#include <stddef.h>
#include <stdint.h>
#include "kernel/typedefs.h"

typedef struct mpu_config_t {
  uintptr_t base;
  uint32_t rasr;
} mpu_config_t;

void pMpu_Startup_Regions(void);
mpu_config_t pMpu_Open_Data(const mpu_config_t *data);
int pMpu_Is_Slot_Address(uintptr_t address);
mpu_regions_t pMpu_Builtin_Regions(enum task_privilege privilege);
void pMpu_Apply(const mpu_config_t *text, const mpu_config_t *data,
                const mpu_config_t *guard);
void pMpu_Enable_Region(unsigned number, const mpu_config_t *conf);

// Access modes are mutually exclusive. Only modes ending in _X allow execution.
// Reject ranges that cannot be mapped exactly, leaving *conf unchanged.
eos_err_code_t pMpu_Set_Region(mpu_config_t *conf, const region_t *region,
                               mpu_access_t access);

#endif

#endif
