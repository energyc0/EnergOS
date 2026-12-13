#include <stddef.h>
#include <stdint.h>

#include "test_support.h"
#include "util/slab.h"

union slab_storage {
  max_align_t alignment;
  uint8_t bytes[160];
};

struct item {
  uint32_t marker;
  uint8_t payload[7];
};

int main(void) {
  union slab_storage storage;
  slab_t slab = {0};
  const size_t object_size = SLAB_ALIGN(sizeof(struct item));
  const size_t capacity = 4;

  TEST_CHECK(Slab_Init(0, storage.bytes, sizeof(storage.bytes),
                       sizeof(struct item)) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, 0, sizeof(storage.bytes), sizeof(struct item)) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, storage.bytes, 0, sizeof(struct item)) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, storage.bytes, sizeof(storage.bytes), 0) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, storage.bytes + 1, sizeof(storage.bytes) - 1,
                       sizeof(struct item)) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, storage.bytes, object_size - 1,
                       sizeof(struct item)) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Slab_Init(&slab, storage.bytes, sizeof(storage.bytes), SIZE_MAX) ==
             EOS_ERR_INVALID_ARGUMENT);

  TEST_CHECK(Slab_Init(&slab, storage.bytes,
                       capacity * object_size + object_size - 1,
                       sizeof(struct item)) == EOS_ERR_OK);
  TEST_CHECK(slab.obj_size == object_size);
  TEST_CHECK(slab.capacity == capacity && slab.free_count == capacity);

  struct item *items[4];
  for (size_t i = 0; i < capacity; i++) {
    items[i] = Slab_Alloc(&slab);
    TEST_CHECK(items[i] != 0);
    TEST_CHECK((uintptr_t)items[i] % _Alignof(struct slab_header) == 0);
    for (size_t j = 0; j < i; j++) TEST_CHECK(items[i] != items[j]);
    items[i]->marker = (uint32_t)(0xA500u + i);
    TEST_CHECK(slab.free_count == capacity - i - 1);
  }
  TEST_CHECK(Slab_Alloc(&slab) == 0);

  for (size_t i = 0; i < capacity; i++)
    TEST_CHECK(items[i]->marker == (uint32_t)(0xA500u + i));

  TEST_CHECK(Slab_Free(&slab, items[1]) == EOS_ERR_OK);
  TEST_CHECK(slab.free_count == 1);
  TEST_CHECK(Slab_Free(&slab, items[1]) == EOS_ERR_EXIST);
  TEST_CHECK(slab.free_count == 1);
  TEST_CHECK(Slab_Free(&slab, (uint8_t *)items[0] + 1) == EOS_ERR_FAULT);
  TEST_CHECK(Slab_Free(&slab, storage.bytes + capacity * object_size) ==
             EOS_ERR_FAULT);
  TEST_CHECK(Slab_Free(&slab, 0) == EOS_ERR_INVALID_ARGUMENT);

  struct item *reused = Slab_Alloc(&slab);
  TEST_CHECK(reused == items[1]);
  TEST_CHECK(Slab_Alloc(&slab) == 0);
  TEST_CHECK(Slab_Free(&slab, reused) == EOS_ERR_OK);
  TEST_CHECK(Slab_Free(&slab, items[0]) == EOS_ERR_OK);
  TEST_CHECK(Slab_Free(&slab, items[2]) == EOS_ERR_OK);
  TEST_CHECK(Slab_Free(&slab, items[3]) == EOS_ERR_OK);
  TEST_CHECK(slab.free_count == capacity);

  TEST_CHECK(Slab_Alloc(0) == 0);
  TEST_CHECK(Slab_Free(0, items[0]) == EOS_ERR_INVALID_ARGUMENT);
  TEST_PASS("slab tests passed");
}
