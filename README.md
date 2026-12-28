# EnergOS

EnergOS is a single-core RTOS for the STM32 NUCLEO-F411RE. The firmware
combines the kernel, drivers, public API and built-in tasks in one ELF.
Applications can also be linked separately for a fixed Flash slot and
loaded from LittleFS. The MPU enforces the active task's memory permissions.

## Build the firmware

Run commands from the repository root. You need CMake 3.31 or newer,
GNU Arm Embedded GCC and Binutils, newlib headers and Python 3.
On Debian or Ubuntu, install the build and development tools with

```sh
sudo apt-get update
sudo apt-get install cmake gcc-arm-none-eabi binutils-arm-none-eabi \
  libnewlib-arm-none-eabi python3 python3-venv openocd minicom gdb-multiarch qemu-system-arm
cmake --version
```

Check the installed CMake version before configuring. Initialize the
[pinned dependencies](third_party/README.md) in a fresh checkout.

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=OFF
cmake --build build
```

Under `build/kernel/`, use `energos.elf` for programming and debugging,
`energos.map` for section addresses and `energos.bin` for the raw image.
The build also generates API symbols in `build/generated/`. Debug is the
default configuration. Rebuild with `cmake --build build` after edits.

## Run on the board

Connect ST-Link and the [W25Q64 storage device](portable/stm32f411re/README.md).
The regular firmware requires a working filesystem. **A failed mount
triggers a format attempt** as described in [storage](middleware/README.md).

```sh
cmake --build build --target flash
cmake --build build --target minicom
```

The flash target programs, verifies and resets the board. The console
uses USART2 at 115200 baud. Press RESET with the terminal open to capture
startup. The default launcher looks for `example.enx` on every boot.
A successful load rewrites USER0. If the file is missing, follow the
[example walkthrough](example/README.md) to build and upload it over USART1.

For debugging, run `cmake --build build --target debug_server` and then
`cmake --build build --target gdb` in a second terminal. The GDB target
also loads the firmware. See the [toolchain guide](toolchain/README.md).

## Tests

Use a separate [test build](tests/README.md) for QEMU and hardware.
`BUILD_TESTING=ON` replaces normal startup with the [board suite](tests/on_device/README.md).
Only the optional `TEST_EXECUTE_USER0=ON` board test programs a test ENX into USER0.

## Module guide

| Area | Where to start |
| --- | --- |
| Applications | [Built-in tasks](apps/README.md) · [Standalone example](example/README.md) |
| Runtime | [Kernel](kernel/README.md) · [User API](user/README.md) · [Utilities](util/README.md) |
| Hardware | [Port interface](portable/README.md) · [STM32F411RE and MPU](portable/stm32f411re/README.md) |
| Storage and transfer | [LittleFS](middleware/README.md) · [UART protocol](scripts/file_exchange/README.md) |
| Loadable images | [SDK](sdk/README.md) · [Slot linker and startup](sdk/portable/stm32f411re/README.md) |
| Development | [Toolchain](toolchain/README.md) · [Dependencies](third_party/README.md) · [Scripts](scripts/README.md) · [Tests](tests/README.md) |

## Contacts



- **Telegram**: @energyc0
- **Email**: maksim.gavrilov.0@mail.ru
