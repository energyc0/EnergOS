# NUCLEO-F411RE tests

Build from the repository root in a separate directory. This uses the same
toolchain and QEMU dependencies as the other test targets.

```sh
cmake -S . -B build-device \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DBUILD_TESTING=ON
cmake --build build-device --target energos.elf
```

Open USART2 through the ST-Link virtual COM port at 115200 baud, 8N1,
with flow control disabled. The following command **programs the board**
and replaces the current firmware. Use the ELF target to preserve the
gap between the boot and kernel sections.

```sh
cmake --build build-device --target flash
```

Press RESET to run again. A successful run ends with
`ENERGOS TESTS PASS`. A failed assertion prints
`ENERGOS TESTS FAIL <suite>:<line>`. For named kernel stages look up
the line in `runner.c`. An interrupted log or a fault without PASS is
a failed run. Allow 30 seconds from reset for a complete UART log.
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
  Execute_File currently returns EOS_ERR_ERROR. The old executable_tests.c
  expects a different ABI and is outside the configured suites. These tests
  do not erase application slots or program an ENX image.

CTest runs the separate QEMU suites, including mock call counts and SVC
register capture. Host Python tests remain separate. Use BUILD_TESTING=OFF
in a separate build directory to produce the regular firmware.
