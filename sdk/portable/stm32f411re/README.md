# STM32F411RE image layout

[energos_add_loadable_program](CMakeLists.txt) resolves the selected slot
from the [board memory map](../../../portable/stm32f411re/memory_map.cmake).
It configures [the linker template](stm32f411re.ld) and imports absolute
API addresses using `--just-symbols`.

## Sections and entry

- `_start` is the first code in TEXT. [crt0.S](crt0.S) branches to
  `main` while preserving LR so returning reaches the task exit routine.
- `.text` includes `.rodata`. Inspect strings with `arm-none-eabi-objdump
  -s -j .text` even when the ELF has no separate `.rodata` section.
- `.data` has a RAM address and a Flash load address immediately after
  TEXT. BSS consumes RAM only. On each launch, `_start` copies `.data`
  from Flash to RAM and clears `.bss` before entering `main`. It preserves
  the task argument in r0 and uses the stack prepared by the kernel.
- The guard starts at the end of BSS rounded up to 256 bytes. The stack
  begins 256 bytes later and grows down from the end of slot RAM. The
  linker requires at least 512 bytes of usable stack.

## ENX v1

The [packer](../../../scripts/pack_enx.py) writes a 40-byte little-endian
header followed by TEXT and the DATA load image. Compare with
[struct enx_header](../../../kernel/executable.h) when changing the layout.

| Offset | Fields |
| --- | --- |
| 0 | 32-bit magic `0xB0BED123` |
| 4 | 16-bit ABI version and 16-bit flags. The packer sets bit 1 for PRIV. |
| 8 | TEXT base and byte length |
| 16 | DATA base and byte length |
| 24 | BSS and stack byte lengths |
| 32 | Total file size including the header |
| 36 | CRC-32 over bytes 0–35 followed by the payload |

Fields from offset 8 onward are 32-bit integers. TEXT and DATA sizes
must be multiples of four. The header records the aligned TEXT base.
The [port](../../../portable/stm32f411re/task.c) supplies the Thumb bit
when publishing the callable entry.
