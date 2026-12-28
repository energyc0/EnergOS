# Filesystem middleware

[fs.h](fs.h) exposes opaque file handles to the kernel. [fs_lfs.c](fs_lfs.c)
translates open flags, seek modes and LittleFS errors. User applications
access this layer through [file descriptors](../kernel/fd.c).

## Initialization and storage

`FS_Init` calls `LFS_Mid_Init` to configure block operations and buffers.
The [production backend](../portable/stm32f411re/lfs_port.c) checks the W25Q64
JEDEC ID before mounting the external SPI device. Its driver is
[w25q64.c](../portable/stm32f411re/w25q64.c). Internal executable Flash
is managed separately by the [loader](../kernel/executable.c).

**Any failed mount after backend initialization triggers a format
attempt and a second mount.** Preserve data before testing a new storage
layout. A failed chip identification returns `EOS_ERR_IO` before mounting.

## File lifetime

1. Open a file with `FS_Open`. A null result can indicate an exhausted
   handle pool or a filesystem error. Each handle has its own static buffer.
2. Check byte counts from `FS_Read` and `FS_Write`. Negative errors are
   represented as `size_t`. A short read can indicate end of file.
3. Use `FS_Seek` and `FS_File_Size` for offsets. `FS_Get_Free_Space`
   estimates available bytes conservatively.
4. Call `FS_Sync` to persist pending writes while keeping a file open.
   Call `FS_Close` once on every exit path and check its result.

[Filesystem tests](../tests/fs_tests.c) supply a RAM-backed implementation
of [LFS_Mid_Init](lfs_middleware.h). They exercise short storage capacity,
sync failures and handle reuse without requiring an SPI chip.
