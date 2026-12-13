#include <stdint.h>

#include "test_support.h"
#include "util/ring_buffer.h"

int main(void) {
  static uint8_t storage[4];
  static uint8_t output[5];
  static ring_buffer_t ring_buffer;

  TEST_CHECK(Ring_Buffer_Init(0, storage, sizeof(storage)) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Ring_Buffer_Init(&ring_buffer, 0, sizeof(storage)) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Ring_Buffer_Init(&ring_buffer, storage, 0) ==
             EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Ring_Buffer_Size(0) == 0);
  TEST_CHECK(Ring_Buffer_Capacity(0) == 0);

  TEST_CHECK(Ring_Buffer_Init(&ring_buffer, storage, sizeof(storage)) ==
             EOS_ERR_OK);
  TEST_CHECK(Ring_Buffer_Capacity(&ring_buffer) == sizeof(storage));
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == 0);
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, 0, 1) == 0);
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "abc", 3) == 3);
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == 3);
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "de", 2) == 1);
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == sizeof(storage));
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "f", 1) == 0);

  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, 2) == 2);
  TEST_CHECK(output[0] == 'a' && output[1] == 'b');
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "ef", 2) == 2);
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == sizeof(storage));
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, sizeof(output)) == 4);
  TEST_CHECK(output[0] == 'c' && output[1] == 'd' && output[2] == 'e' &&
             output[3] == 'f');
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == 0);
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, sizeof(output)) == 0);

  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "abc", 3) == 3);
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, 2) == 2);
  TEST_CHECK(output[0] == 'a' && output[1] == 'b');
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "def", 3) == 3);
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, 4) == 4);
  TEST_CHECK(output[0] == 'c' && output[1] == 'd' && output[2] == 'e' &&
             output[3] == 'f');

  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, "xy", 2) == 2);
  TEST_CHECK(Ring_Buffer_Clear(&ring_buffer) == EOS_ERR_OK);
  TEST_CHECK(Ring_Buffer_Size(&ring_buffer) == 0);
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, output, sizeof(output)) == 0);
  TEST_CHECK(Ring_Buffer_Write(&ring_buffer, 0, 0) == 0);
  TEST_CHECK(Ring_Buffer_Read(&ring_buffer, 0, 0) == 0);
  TEST_CHECK(Ring_Buffer_Clear(0) == EOS_ERR_INVALID_ARGUMENT);
  TEST_CHECK(Ring_Buffer_Size(0) == 0);

  TEST_PASS("ring buffer tests passed");
}
