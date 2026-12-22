#ifndef KERNEL_TYPEDEFS_H
#define KERNEL_TYPEDEFS_H

#include "portable/kernel_config.h"
#include "user/typedefs.h"

/* Opaque storage for statically allocated spinlocks. */
typedef struct spinlock {
  uintptr_t _opaque[3];
} spinlock_t;

#define SPINLOCK_INIT() {0}

#define RAMFUNC __attribute__((section(".ramfunc")))

#endif