#include "mpu.h"
#include "scheduler.h"

// Convert a byte size to the RASR.SIZE encoding. Sizes that are not a power
// of two are rounded up, so callers must pass MPU-compatible region sizes.
uint32_t pMpu_Size_Field(size_t size) {
  uint32_t field = 0;
  while (((size_t)1u << (field + 1u)) < size) field++;
  return field;
}