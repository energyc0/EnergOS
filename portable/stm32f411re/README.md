# STM32F411RE port

[Reset_Handler](startup.c) prepares memory, HAL, UART and MPU, then calls
the [kernel](../../kernel/README.md) or the [device tests](../../tests/on_device/README.md).
[CMake](CMakeLists.txt) generates the linker script and memory constants
from [memory_map.cmake](memory_map.cmake). Review the [firmware template](stm32f411re.ld),
[SDK template](../../sdk/portable/stm32f411re/stm32f411re.ld) and `energos.map`
together when changing an address.

## Wiring

| Interface | Pins | Use |
| --- | --- | --- |
| USART2 | PA2 TX, PA3 RX | ST-Link console, 115200 baud |
| USART1 | PA9 TX, PA10 RX | [File transfer](../../scripts/file_exchange/README.md), 115200 baud |
| SPI1 | PA4 CS, PA5 SCK, PA6 MISO, PA7 MOSI | W25Q64 external [storage](../../middleware/README.md) |

[UART](uart.c) uses DMA2 streams 2 and 7 for USART1 and DMA1 streams 5
and 6 for USART2. PA5 also drives the board LED. Check pin configuration
before combining LED tests with SPI storage.

## Flash and RAM

| Area | Flash base | Flash size | RAM base | RAM size |
| --- | --- | --- | --- | --- |
| Boot | `0x08000000` | 16 KiB | — | — |
| USER0 | `0x08004000` | 16 KiB | `0x2001A000` | 8 KiB |
| USER1 | `0x08008000` | 16 KiB | `0x2001C000` | 8 KiB |
| USER2 | `0x0800C000` | 16 KiB | `0x2001E000` | 8 KiB |
| Kernel | `0x08010000` | 64 KiB | `0x20000000` | 64 KiB |
| Built-in user image | `0x08020000` | 128 KiB | `0x20010000` | 40 KiB |

The upper 256 KiB of Flash starts at `0x08040000`. Only USER0–USER2
have entries in the [Flash driver's slot table](flash.c). At reset
`.ramfunc_kernel` is copied to the 2 KiB window at `0x2000E800` below
the 4 KiB main stack. The loader maps its target slot as writable DATA.

## MPU and dispatch

[MPU setup](mpu.c) uses `MPU_HARDFAULT_NMI`. The privileged background
map is disabled and MPU checks remain active in HardFault and NMI.

### Static regions

- 0 — boot area, 16 KiB at `0x08000000`, privileged read-only.
- 1 — kernel text, 64 KiB at `0x08010000`, privileged read-only.
- 2 — kernel RAM, 64 KiB at `0x20000000`, privileged read/write, XN.
- 3 — peripherals, 512 MiB at `0x40000000`, privileged read/write, XN.
- 6 — shared public user API, 16 KiB at `0x08020000`, read-only, executable.

### Per-task regions

- 4 — task data, RW and XN. Static user tasks map user RAM with the top
  three 8 KiB subregions disabled. Loadable tasks map their data slot.
- 5 — task text, read-only and executable. User tasks map either the
  monolithic image (128 KiB) or their flash slot.
- 7 — stack guard, 256 bytes with no access.

Kernel tasks explicitly map kernel RAM and text. Region 5 has priority
over region 4, allowing the loader to execute its RAM functions. The
port temporarily changes DATA to write a new stack frame and restores
the previous mapping afterward.

[context_switch.S](context_switch.S) saves R4–R11 and EXC_RETURN on PSP.
[task.c](task.c) applies prepared region configurations on each switch.
For an instruction fault, compare the PC with the active TEXT region.
For a data fault, check MMARVALID before interpreting MMFAR. Resolve
addresses against the exact ELF that supplied the code, including the
separate slot ELF for a loadable program.
