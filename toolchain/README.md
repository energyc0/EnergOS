# Cortex-M4 cross-compilation profile

[stm32f411re.cmake](stm32f411re.cmake) selects the Generic CMake system,
`arm-none-eabi-gcc` for C and assembly, GNU Binutils and the `gcc` runtime
library. Compiler probes build static libraries. Both firmware and SDK
must use compatible architecture options.

| Setting | Value |
| --- | --- |
| Platform and processor | `stm32f411re`, `cortex-m4` |
| Instruction set | `-mcpu=cortex-m4 -mthumb` |
| Floating-point ABI | `-mfpu=fpv4-sp-d16 -mfloat-abi=hard` |
| Device defines | `STM32F411xE`, `USE_HAL_DRIVER` |
| Serial defaults | `/dev/ttyACM0`, 115200 baud |
| OpenOCD configuration | `interface/stlink.cfg` and `target/stm32f4x.cfg` |
| QEMU | `qemu-system-arm` with `netduinoplus2` |

## Build and debug

Use the [root commands](../README.md) with a fresh build directory when
changing toolchains. The profile chooses the [port](../portable/README.md)
and [architecture dependencies](../third_party/architectures/cortex-m4/README.md).
The port generates the linker script. Edit its source template to change
section placement.

The `flash` target starts its own OpenOCD process. Stop any existing
server using the probe before running it. For debugging, start
`debug_server` and run `gdb` separately. [The GDB target](../kernel/CMakeLists.txt)
connects to port 3333, resets and halts the MCU, runs `load` and sets
a breakpoint at `Reset_Handler`. Both commands can rewrite device Flash.

For another console device, run `minicom -D /dev/ttyACM1 -b 115200`
with the actual port or change `MCU_DEVICE_FILE` before configuring.
