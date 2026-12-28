# Freestanding utilities

[UTILITY](CMakeLists.txt) supplies memory, string and allocation helpers
for the kernel and user code. Functions listed in
[user/api_exports.txt](../user/api_exports.txt) are also available to
[loadable applications](../sdk/README.md).

| Header | Use and constraints |
| --- | --- |
| [slab.h](slab.h) | Fixed-size objects from caller-owned, pointer-aligned storage. `Slab_Init` rounds the stride up to pointer alignment. `Slab_Alloc` returns NULL on exhaustion. |
| [ring_buffer.h](ring_buffer.h) | Byte queue for one producer and one consumer. Initialize it before use and retain the backing array. Reads and writes return the number of bytes actually transferred. |
| [string.h](string.h) | Freestanding string and memory operations implemented in [util.c](util.c). Use bounded scans for fixed-size buffers. |
| [util.h](util.h) | Decimal and hexadecimal conversion, array length and `CONTAINER_OF` for embedded list nodes. |
| [crc32.h](crc32.h) | CRC-32/ISO-HDLC over complete buffers or successive chunks. |

Serialize access to a shared slab. Free each object once and stop using
its contents immediately because the free list occupies the object itself.
A full ring can return zero from a write. Retain the unsent suffix.

## Streaming CRC

`CRC32_Update` returns the running state. Apply the final XOR once after
the last chunk, as in the [ENX loader](../kernel/executable.c).

```c
uint32_t crc = CRC32_Update(UINT32_MAX, first, first_size);
crc = CRC32_Update(crc, second, second_size) ^ UINT32_MAX;
```

Run the [QEMU suites](../tests/README.md) with the CTest filter
`-R '^(slab|ring_buffer|util)_tests$'`.
