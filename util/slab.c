#include "slab.h"

#include <stdint.h>

int Slab_Init(slab_t* slab, void* memory, size_t memory_size,
              size_t req_obj_size) {
  if (!slab || !memory || memory_size == 0 || req_obj_size == 0 ||
      req_obj_size > SIZE_MAX - (sizeof(void*) - 1)) {
    return -1;
  }

  if ((uintptr_t)memory % _Alignof(struct slab_header) != 0) return -1;

  // Align object size
  size_t aligned_size = SLAB_ALIGN(req_obj_size);
  if (aligned_size < SLAB_MIN_OBJ_SIZE) {
    aligned_size = SLAB_MIN_OBJ_SIZE;
  }

  // Check if at least one object fits
  if (memory_size < aligned_size) {
    return -1;
  }

  slab->obj_size = aligned_size;
  slab->capacity = memory_size / aligned_size;
  slab->free_count = slab->capacity;
  slab->memory = (uint8_t*)memory;

  // Initialize free list
  // We use the memory of objects themselves to store pointers to next free
  // objects
  slab->free_list = (struct slab_header*)slab->memory;

  struct slab_header* current = slab->free_list;
  for (size_t i = 1; i < slab->capacity; i++) {
    struct slab_header* next =
        (struct slab_header*)(slab->memory + i * slab->obj_size);
    current->next = next;
    current = next;
  }
  current->next = NULL;
  return 0;
}

void* Slab_Alloc(slab_t* slab) {
  if (!slab || slab->free_count == 0) {
    return NULL;  // Memory exhausted
  }

  // Take first element from free list
  struct slab_header* allocated_ptr = slab->free_list;

  // Head of list becomes next element
  slab->free_list = allocated_ptr->next;

  slab->free_count--;

  return allocated_ptr;
}

int Slab_Free(slab_t* slab, void* ptr) {
  if (!slab || !ptr) {
    return 0;
  }

  uintptr_t start = (uintptr_t)slab->memory;
  uintptr_t address = (uintptr_t)ptr;
  size_t slab_size = slab->capacity * slab->obj_size;
  if (address < start || address - start >= slab_size ||
      (address - start) % slab->obj_size != 0) {
    return 0;
  }

  for (struct slab_header* free_obj = slab->free_list; free_obj != NULL;
       free_obj = free_obj->next) {
    if (free_obj == ptr) return 0;
  }

  // Add freed block to the beginning of free list
  ((struct slab_header*)ptr)->next = slab->free_list;
  slab->free_list = (struct slab_header*)ptr;

  slab->free_count++;
  return 1;
}