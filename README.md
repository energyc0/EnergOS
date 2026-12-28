# EnergOS

A simple RTOS for STM32 NUCLEO F411RE boards.

The project is built with a Cortex-M4 cross compiler. The kernel and user tasks
are compiled together with STM32 HAL into `.elf` and `.bin` firmware images.

The project can be configured for a different platform; all platform-dependent components have been moved into separate modules.

## Requirements

- CMake 3.31 or newer;
- ARM GCC: `arm-none-eabi-gcc`;
- ARM Binutils: `arm-none-eabi-objcopy`;
- OpenOCD for flashing and debugging;
- Minicom for serial communication;
- `gdb-multiarch` for debugging;
- `qemu-system-arm` for tests.

On Ubuntu or Debian, install the required packages with:

```sh
sudo apt-get update
sudo apt-get install cmake gcc-arm-none-eabi binutils-arm-none-eabi \
  libnewlib-arm-none-eabi openocd minicom gdb-multiarch qemu-system-arm
```

After cloning the repository, initialize its submodules:

```sh
git submodule update --init --recursive
```

## Building the firmware

Use [toolchain/stm32f411re.cmake](toolchain/stm32f411re.cmake) for the built-in STM32F411RE profile:

```sh
cmake -B build \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/stm32f411re.cmake
cmake --build build
```

Build artifacts are written to [build/kernel/](build/kernel/):

- `energos.elf` — firmware for debugging and flashing;
- `energos.bin` — binary firmware image;
- `energos.map` — memory and section map.

To build with debug symbols, specify the build type:

```sh
cmake -B build \
  -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/stm32f411re.cmake
cmake --build build
```

The build directory does not need to be reconfigured for a normal rebuild.

## Flashing and working with the MCU

The toolchain uses these defaults:

- serial device: `/dev/ttyACM0`;
- UART baud rate: `115200`;
- ST-Link interface: `interface/stlink.cfg`;
- OpenOCD target: `target/stm32f4x.cfg`.

Connect the board and start the OpenOCD debug server:

```sh
cmake --build build --target debug_server
```

Flash the firmware to the MCU with:

```sh
cmake --build build --target flash
```

For debugging, start `debug_server`, then run this in another terminal:

```sh
cmake --build build --target gdb
```

## Transferring files over FILE_UART

`UART_CHANNEL_FILE` is USART1 on PA9 (TX) and PA10 (RX) by default, configured at
115200 baud. Connect a 3.3 V USB-to-UART adapter with crossed TX/RX lines and a
shared ground. The ST-Link virtual COM port is connected to the separate
`UART_CHANNEL_USER` USART2 channel.

Install the host-side serial dependency and send a file to the MCU:

```sh
python3 -m pip install pyserial
python3 scripts/send_file_uart.py --port /dev/ttyUSB0 ./local-file.bin
```

By default, the MCU saves the file under its source filename. Override that
name with `--remote-name`, and use `--baudrate` or `--timeout` if needed:

```sh
python3 scripts/send_file_uart.py --port /dev/ttyUSB0 \
  --remote-name config.bin --baudrate 115200 ./local-file.bin
```

To transfer a file from the MCU to another device, connect the target
receiver's RX to PA9, TX to PA10, and ground to ground. The receiver must
implement the protocol in `kernel/file_rx_tx.h`.

To receive a file that is initiated by firmware, run:

```sh
python3 scripts/receive_file_uart.py --port /dev/ttyUSB0 --output ./received.bin
```

Firmware can initiate the same protocol by calling `File_Send("filename.bin")`.
It sends `0xAB`, waits for `0xAC`, exchanges the filename and 32-bit
little-endian file size, accepts a 16-bit little-endian chunk size, and sends
each chunk plus CRC-32/ISO-HDLC. The receiver may respond with `0xAD` to
request retransmission or `0xAC` to accept a chunk.

The host can also request an existing MCU file:

```sh
python3 scripts/receive_file_uart.py --port /dev/ttyUSB0 \
  --request config.bin --output ./config.bin
```

This sends `0xA0`, the requested filename, then follows the same metadata,
chunk, and CRC exchange.

To view UART output, open the serial port with Minicom:

```sh
cmake --build build --target minicom
```

If the board is connected through a different device, change `MCU_DEVICE_FILE`
in the toolchain file before configuring the project.

## Task execution and replacement

`Execute(name, entry, param, privilege)` replaces the calling
task through SVCall. Both kernel and user tasks must use this interface.
The caller must run in Thread mode using PSP with interrupts enabled.

Kernel tasks can start both kernel and user tasks.
User tasks cannot elevate their privileges.

A successful call never returns. Returning indicates failure.

The new task starts at `entry(param)` through SVC exception return.
Returning from the entry point calls `Kernel_Exit()` for kernel tasks
or `Exit()` for user tasks.

Use `Create()` to start a separate user task.

`Execute_File(filename, slot, flags)` is not implemented yet and
returns `EOS_ERR_ERROR` without writing Flash.

The replacement preserves the task slot and TID.
Dropping privileges switches to the user stack and updates MPU mappings.
The stack is reinitialized before exception return.

The name is copied. Objects referenced by `param` must outlive the old
stack and be accessible to the replacement task.
Invalid arguments cause the function to return without replacing
the current task.

**Release held mutexes and return semaphore permits before replacement.**
The unchanged TID still owns its mutexes. Replacement does not report
`S_DEADTASK`, wake waiters or restore semaphore counts. Waiters may remain
blocked indefinitely.

File descriptor and UART cleanup on replacement and the behavior of
`Wait()` across replacement remain open issues.

## Tests

With `BUILD_TESTING=ON`, `energos.elf` runs the [on-device tests](tests/on_device/README.md)
from `Reset_Handler()` before the normal `main()` would run. The test image
uses the production kernel, a RAM-backed LittleFS volume and the board LED.
Read the result on USART2 at 115200 baud. Set `BUILD_TESTING=OFF` to build
the normal firmware.

The tests are compiled for Cortex-M4 and run with QEMU. The task and
synchronization tests compile production kernel sources and redirect platform
functions to the QEMU test port. The port test runs the real Cortex-M4 port
implementation.

Configure a separate build with tests enabled:

```sh
cmake -B build \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/stm32f411re.cmake \
  -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build/tests --output-on-failure
```

QEMU uses the `netduinoplus2` machine, which emulates a Cortex-M4 board.
Running the tests requires `arm-none-eabi-gcc` and `qemu-system-arm`.

Check the build and source formatting with:

```sh
./scripts/build_and_lint.sh
```

The script builds the firmware, runs `run-clang-tidy`, and checks source
formatting with `clang-format-22`.

## MPU and memory layout

The STM32F411RE port enables the MPU with `HAL_MPU_Enable(MPU_HARDFAULT_NMI)`:
`MPU_CTRL.PRIVDEFENA` is clear and `HFNMIENA` is set, so every access must be
covered by an enabled MPU region, including privileged code and HardFault/NMI
handlers. The Private Peripheral Bus at `0xE0000000` is not checked by the MPU,
but priveleged tasks have access to the PPB (check documentation).

Static MPU regions:

- 0 — boot area, 16 KiB at `0x08000000`, privileged read-only;
- 1 — kernel text, 64 KiB at `0x08010000`, privileged read-only;
- 2 — kernel RAM, 64 KiB at `0x20000000`, privileged read/write, XN;
- 3 — peripherals, 512 MiB at `0x40000000`, privileged read/write, XN;
- 6 — shared public user API, 16 KiB at `0x08020000`, read-only, executable.

Per-task regions installed on every context switch:

- 4 — task data, RW and XN. Static user tasks map user RAM with the top
  three 8 KiB subregions disabled. Loadable tasks map their data slot.
- 5 — task text, read-only and executable. User tasks map either the
  monolithic image (128 KiB) or their flash slot.
- 7 — stack guard, 256 bytes with no access.

Ordinary kernel tasks explicitly map kernel RAM and text in regions 4 and 5.
The port temporarily uses region 4 for privileged access to static user RAM
during stack initialization and event cleanup, then restores its prior state.
Tasks with the same privilege inherit their parent's text and data bounds.
Each child needs a separate stack accessible in its address space.

At reset the firmware copies `.ramfunc_kernel` into the 2 KiB window at
`0x2000E800`. Pass TEXT, DATA and STACK as `const region_t *` to
`Task_Create_With_Region`. The function copies the configuration during
creation. Pass NULL for both TEXT and DATA to inherit them, or NULL for STACK
to select a separate static stack. A supplied stack must have a reserved
guard area directly below it. The ENX loader executes in this RAM window
and maps the target Flash slot as writable, non-executable data.
The port rejects boundaries it cannot represent exactly. Context switches
install the prepared text, data and guard configurations.

Flash layout:

- `0x08000000` — 16 KiB boot area;
- `0x08004000..0x0800FFFF` — three 16 KiB loadable slots;
- `0x08010000` — 64 KiB kernel;
- `0x08020000` — 128 KiB monolithic user image;
- `0x08040000..0x0807FFFF` — two 128 KiB loadable slots.

User RAM is 64 KiB at `0x20010000`. Static user data and task stacks occupy
the lower part; the top three 8 KiB subregions at `0x2001A000`, `0x2001C000`,
and `0x2001E000` are reserved for loadable task data.

## Project structure

- `kernel/` — OS core, task scheduler, synchronization, and system calls;
- `portable/` — platform support code and task context switching;
- `portable/stm32f411re/` — STM32F411RE port implementation;
- `user/` — user tasks, console, and system services;
- `util/` — shared utility functions;
- `tests/` — tests and startup code for QEMU;
- `toolchain/` — CMake toolchain and linker scripts;
- `third_party/` — STM32 HAL and third-party components.

# Contacts

- **Telegram**: @energyc0
- **Email**: maksim.gavrilov.0@mail.ru
