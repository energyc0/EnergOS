#ifndef KERNEL_TYPEDEFS_H
#define KERNEL_TYPEDEFS_H

#include <stddef.h>
#include <stdint.h>
#include "portable/kernel_config.h"
#include "user/typedefs.h"

typedef struct {
  uintptr_t base;
  size_t size;
} region_t;

#ifdef USE_MPU

typedef struct mpu_config_t mpu_config_t;

typedef enum {
  /* Nobody can access. */
  MPU_ACC_NONE = 0,

  /* Privileged-only, no execute.  Typical: kernel .data/.bss. */
  MPU_ACC_PRIV_RO = 1,
  MPU_ACC_PRIV_RW = 2,

  /* Privileged-only.  Typical: kernel .text. */
  MPU_ACC_PRIV_RO_X = 3,
  MPU_ACC_PRIV_RW_X = 4,

  /* Priv RW, user RO (no execute).  Typical: shared read-only config. */
  MPU_ACC_PRIV_RW_USER_RO = 5,
  /* Same with execute (rare — user executes shared lib, but cannot write it).
   */
  MPU_ACC_PRIV_RW_USER_RO_X = 6,

  /* Both priv and user, no execute.  Typical: user .data/.bss, shared buffers.
   */
  MPU_ACC_FULL_RO = 7,
  MPU_ACC_FULL_RW = 8,

  /* Both priv and user, execute allowed.  Typical: XIP .text, shared lib. */
  MPU_ACC_FULL_RO_X = 9,
  MPU_ACC_FULL_RW_X = 10,
} mpu_access_t;

// Region sizes are in bytes, before conversion to MPU size fields.
typedef struct {
  region_t text;
  region_t data;
  region_t stack;
} mpu_regions_t;
#endif

/* Opaque storage for statically allocated spinlocks. */
typedef struct spinlock {
  uintptr_t _opaque[3];
} spinlock_t;

#define SPINLOCK_INIT() {0}

#define EOS_ERR_TO_UINT32(error) ((uint32_t)(eos_err_code_t)(error))

#define RAMFUNC_KERNEL __attribute__((section(".ramfunc_kernel")))
#define RAMFUNC_USER __attribute__((section(".ramfunc_user")))

#define ACTUAL_LOAD_SLOTS_COUNT

#endif
