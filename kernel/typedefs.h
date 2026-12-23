#ifndef KERNEL_TYPEDEFS_H
#define KERNEL_TYPEDEFS_H

#include "portable/kernel_config.h"
#include "user/typedefs.h"

/* Opaque storage for statically allocated spinlocks. */
typedef struct spinlock {
  uintptr_t _opaque[3];
} spinlock_t;

#define SPINLOCK_INIT() {0}

#define EOS_ERR_TO_UINT32(error) ((uint32_t)(eos_err_code_t)(error))

#define RAMFUNC_KERNEL __attribute__((section(".ramfunc_kernel")))
#define RAMFUNC_USER __attribute__((section(".ramfunc_user")))
#endif