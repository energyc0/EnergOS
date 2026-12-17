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

Use [toolchain/cortex-m4.cmake](toolchain/cortex-m4.cmake) for the built-in STM32F411RE profile:

```sh
cmake -B build \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/cortex-m4.cmake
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
  -DCMAKE_TOOLCHAIN_FILE=toolchain/cortex-m4.cmake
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

## Tests

The tests are compiled for Cortex-M4 and run with QEMU. The task and
synchronization tests compile production kernel sources and redirect platform
functions to the QEMU test port. The port test runs the real Cortex-M4 port
implementation.

Configure a separate build with tests enabled:

```sh
cmake -B build \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_TOOLCHAIN_FILE=toolchain/cortex-m4.cmake \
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

The STM32F411RE port enables the MPU with `MPU_PRIVILEGED_DEFAULT`
(`MPU_CTRL.PRIVDEFENA`). Privileged code (interrupt handlers and kernel tasks)
can use the default Cortex-M4 memory map for addresses not covered by an
enabled MPU region. Unprivileged user tasks can only access explicitly mapped
regions. An enabled region always overrides the default map, including for
privileged code.

Static MPU regions:

- 0 — boot area, 16 KiB at `0x08000000`;
- 6 — shared public user API, 16 KiB at `0x08020000`.

Per-task regions installed on every context switch:

- 4 — task text: monolithic user image (128 KiB), kernel text, or a loadable
  program's flash slot;
- 5 — task data: static user RAM (top three 8 KiB subregions disabled),
  kernel RAM, or a loadable program's data slot;
- 7 — stack guard: 256 bytes, no access.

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
