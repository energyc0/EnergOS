# NUCLEO-F411RE tests

See the [test overview](../README.md) for QEMU and host tests.

Build from the repository root in a separate directory. This uses the same
toolchain and QEMU dependencies as the other test targets.

```sh
cmake -S . -B build-device \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DBUILD_TESTING=ON
cmake --build build-device --target energos.elf
```

The default build simulates application Flash calls. To execute the ENX
payload from physical Flash, configure a separate build. **Each reset of
this image erases and rewrites USER0** (0x08004000–0x08007fff). Preserve
any required slot contents before flashing it.

```sh
cmake -S . -B build-device-slot \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DBUILD_TESTING=ON -DTEST_EXECUTE_USER0=ON
cmake --build build-device-slot --target energos.elf
```

Open USART2 through the ST-Link virtual COM port at 115200 baud, 8N1,
with flow control disabled. The following command **programs the board**
and replaces the current firmware. Use the ELF target to preserve the
gap between the boot and kernel sections. Substitute `build-device-slot`
to flash the physical USER0 test.

```sh
cmake --build build-device --target flash
```

Press RESET to run again. A successful run ends with
`ENERGOS TESTS PASS`. A failed assertion prints
`ENERGOS TESTS FAIL <suite>:<line>`. For named kernel stages look up
the line in `runner.c`. User assertions identify the line in `user_tests.c`.
For `USER0 exit`, values 1–5 identify the assembly stages listed below.
An interrupted log or a fault without PASS is a failed run.
Allow 30 seconds from reset for a complete UART log.
The supervisor timeout requires a functioning tick and scheduler.

## Coverage

- Reset initializes the production clock, UART, VTOR and MPU. The test
  branch skips the normal main and starts the scheduler with supervisor,
  UART queue, reaper, idle and alarm tasks.
- Slab, ring buffer, utility and LittleFS tests reuse the QEMU sources.
  The board uses ten 256-byte blocks in kernel RAM and links the test
  implementation of LFS_Mid_Init. Formatting affects only this RAM disk.
  The test configuration builds LittleFS with -Os to fit kernel flash.
- Kernel checks cover interrupt masking, the initial exception frame,
  task pool exhaustion and reuse, descriptor limits, event queues,
  reaping a blocked task, MPU regions and running code from kernel RAM.
- The application runs in the user MPU regions. It exercises real SVC
  calls, timer preemption, sleep, wakeup, wait, task exit, mutexes,
  semaphores, events, UART, file I/O and GPIO. LED0 is briefly driven high.
- Execute covers kernel to kernel, kernel to user and user to user,
  rejection of privilege elevation, TID preservation and register clearing.
  Invalid names, privilege values and an entry with a cleared Thumb bit
  must leave the caller running.
- `RUN counting semaphore` saturates a counter, drains both permits and
  blocks two tasks. Each give must wake exactly one waiter.
- `RUN context` compares R4–R11 against task-specific patterns over 16
  rounds in each of two tasks. One round requires timer preemption while
  the registers are live. The others use SVC Yield. Both tasks yield
  inside a mutex and check the final count of 32 updates.
- `RUN syscalls` covers an unknown syscall, invalid semaphore and buffer
  addresses, high event bits, and Wait across a child's Execute. Raw
  Execute calls also exercise invalid 32-bit privilege values in r12.

## Load_Task and Execute

Both builds use the real SVC, scheduler, loader, MPU and RAM-backed
LittleFS. The tests generate a 40-byte ENX header and a 260-byte payload
from `probes.S`. The two Flash modes use the same test data.

- `RUN load args` checks null and inaccessible arguments, an unterminated
  path, and read-only, misaligned and partially accessible result buffers.
- `RUN load errors` exercises invalid slots and request reuse after missing
  files. It rejects truncated files, CRC errors, kernel and unsupported
  flags, invalid addresses, section sizes and stack layouts. Header changes
  get a fresh CRC. Each rejected load must preserve the caller's entry
  pointer, TID and privilege.
- `RUN load image` injects an erase error and a timeout on the second
  program chunk. Both attempts use simulated Flash. A successful retry
  must restart at offset zero, write 256 and 4 bytes, and reject reloading
  the occupied slot. Execute must reject an unloaded slot, an even address,
  an interior Thumb address and privilege elevation.
- With `TEST_EXECUTE_USER0=ON`, the successful retry uses physical Flash.
  `RUN execute USER0` transfers control to the slot. The payload checks
  CONTROL, SP and TID after yielding (1), opens /device using a slot string
  (2), rejects a read into the guard (3), reads abc into the stack and
  closes the file (4), then writes `RUN USER0 file OK` (5). The exit hook
  checks the report, original TID, MPU attributes and Flash CRC.
- `RUN load metadata` checks the payload CRC, operation counts, busy flag,
  Thumb entry, slot boundaries, guard alignment after DATA and BSS, and
  stack bounds. The supervisor also checks CFSR before reporting PASS.

CTest runs the separate QEMU suites, including mock call counts and SVC
register capture. Host Python tests remain separate. Use BUILD_TESTING=OFF
in a separate build directory to produce the regular firmware.
