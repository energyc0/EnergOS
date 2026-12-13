#include "ring_buffer.h"

#include "util/string.h"
#include "util/util.h"

eos_err_code_t Ring_Buffer_Init(ring_buffer_t* ring_buffer, void* data,
                                size_t capacity) {
  if (ring_buffer == 0 || data == 0 || capacity == 0)
    return EOS_ERR_INVALID_ARGUMENT;

  ring_buffer->head = 0;
  ring_buffer->tail = 0;
  atomic_init(&ring_buffer->size, 0);
  ring_buffer->data = data;
  ring_buffer->capacity = capacity;

  return EOS_ERR_OK;
}

size_t Ring_Buffer_Write(ring_buffer_t* ring_buffer, const void* data,
                         size_t length) {
  if (ring_buffer == 0 || data == 0 || length == 0) {
    return 0;
  }

  size_t written = ring_buffer->capacity - atomic_load(&ring_buffer->size);
  if (written > length) written = length;

  size_t first_chunk = ring_buffer->capacity - ring_buffer->tail;
  if (first_chunk > written) first_chunk = written;

  // NOLINTBEGIN(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
  memcpy(ring_buffer->data + ring_buffer->tail, data, first_chunk);
  memcpy(ring_buffer->data, (const uint8_t*)data + first_chunk,
         written - first_chunk);
  // NOLINTEND(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)

  ring_buffer->tail = (ring_buffer->tail + written) % ring_buffer->capacity;
  atomic_fetch_add(&ring_buffer->size, written);
  return written;
}

size_t Ring_Buffer_Read(ring_buffer_t* ring_buffer, void* data, size_t length) {
  if (ring_buffer == 0 || data == 0 || length == 0) {
    return 0;
  }

  size_t read = atomic_load(&ring_buffer->size);
  if (read > length) read = length;

  size_t first_chunk = ring_buffer->capacity - ring_buffer->head;
  if (first_chunk > read) first_chunk = read;

  // NOLINTBEGIN(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)
  memcpy(data, ring_buffer->data + ring_buffer->head, first_chunk);
  memcpy((uint8_t*)data + first_chunk, ring_buffer->data, read - first_chunk);
  // NOLINTEND(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)

  ring_buffer->head = (ring_buffer->head + read) % ring_buffer->capacity;
  atomic_fetch_sub(&ring_buffer->size, read);
  return read;
}

eos_err_code_t Ring_Buffer_Clear(ring_buffer_t* ring_buffer) {
  if (ring_buffer == 0) return EOS_ERR_INVALID_ARGUMENT;
  ring_buffer->head = 0;
  ring_buffer->tail = 0;
  atomic_store(&ring_buffer->size, 0);
  return EOS_ERR_OK;
}

size_t Ring_Buffer_Size(const ring_buffer_t* ring_buffer) {
  if (ring_buffer == 0) return 0;
  return atomic_load(&ring_buffer->size);
}

size_t Ring_Buffer_Capacity(const ring_buffer_t* ring_buffer) {
  if (ring_buffer == 0) return 0;
  return ring_buffer->capacity;
}
