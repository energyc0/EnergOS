#ifndef SLAB_H
#define SLAB_H

#include <stddef.h>
#include <stdint.h>
#include "kernel/typedefs.h"

#define SLAB_MIN_OBJ_SIZE sizeof(void*)
// Align memory to word boundary (4 bytes for 32-bit MCUs)
#define SLAB_ALIGN(size) (((size) + sizeof(void*) - 1) & ~(sizeof(void*) - 1))

struct slab_header {
  struct slab_header* next;
};

typedef struct slab {
  size_t obj_size;    // Actual size of one object (with alignment)
  size_t capacity;    // Total number of objects in this slab
  size_t free_count;  // Current number of free objects
  struct slab_header*
      free_list;    // Pointer to first free object (head of free list)
  uint8_t* memory;  // Start of memory region allocated for this slab
} slab_t;

/**
    Initialize slab allocator over pre-allocated memory array
    slab - Pointer to slab_t structure
    memory - Pointer to start of raw memory (e.g., global array)
    memory_size - Total size of allocated memory in bytes
    req_obj_size - Requested size of one object
    return 0 on success, -1 on error (e.g., memory too small)
 */
eos_err_code_t Slab_Init(slab_t* slab, void* memory, size_t memory_size,
                         size_t req_obj_size);

/**
    Allocate one object from slab
    slab - Pointer to initialized slab
    return pointer to allocated object or NULL if memory exhausted
 */
void* Slab_Alloc(slab_t* slab);

/**
    Free object, returning it to slab
    slab - Pointer to slab
    ptr - Pointer to object to free (must have been obtained via slab_alloc)
    return 0 on error, 1 on success.
 */
eos_err_code_t Slab_Free(slab_t* slab, void* ptr);

#endif