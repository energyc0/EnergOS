#ifndef KERNEL_RING_BUFFER_H
#define KERNEL_RING_BUFFER_H

#include <stddef.h>
#include <stdint.h>

typedef struct ring_buffer {
  uint8_t* data;
  size_t capacity;
  size_t head;  // Read here
  size_t tail;  // Write here
  size_t size;
} ring_buffer_t;

// Initialize a ring buffer over caller-owned storage. Returns 0 on success.
int Ring_Buffer_Init(ring_buffer_t* ring_buffer, void* data, size_t capacity);

// Write/read as many bytes as fit/are available and return the byte count.
// If user passes 0 for the ring buffer, data, or length, 0 is returned. The
// ring buffer is not modified in this case. If the ring buffer is full, 0 is
// returned for writes. If the ring buffer is empty, 0 is returned for reads.
// The ring buffer must be initialized before use.

size_t Ring_Buffer_Write(ring_buffer_t* ring_buffer, const void* data,
                         size_t length);
size_t Ring_Buffer_Read(ring_buffer_t* ring_buffer, void* data, size_t length);

// Discard all buffered bytes without changing its storage.
void Ring_Buffer_Clear(ring_buffer_t* ring_buffer);
size_t Ring_Buffer_Size(const ring_buffer_t* ring_buffer);
size_t Ring_Buffer_Capacity(const ring_buffer_t* ring_buffer);

#endif
