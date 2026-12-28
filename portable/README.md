# Port interface

The kernel includes headers from this directory. [CMake](CMakeLists.txt)
selects the implementation named by `PLATFORM` in the
[toolchain](../toolchain/README.md). Port entry points use the `p` prefix.
The current implementation is [STM32F411RE](stm32f411re/README.md).

| Contract | Responsibility |
| --- | --- |
| [kernel_config.h](kernel_config.h) | Task and descriptor limits, stack size, tick interval, DMA buffers and platform configuration |
| [scheduler.h](scheduler.h) | Task entry validation, initial stack, context installation, replacement and dispatch |
| [irq.h](irq.h) and [time.h](time.h) | Interrupt state and tick source |
| [syscall.h](syscall.h) | Compatibility include for the user syscall transport |
| [flash.h](flash.h) | Slot lookup and RAM-resident erase and program operations |
| [board.h](board.h), [rm_gpio.h](rm_gpio.h), [uart.h](uart.h) | Board controls, resource-managed GPIO and serial I/O |

## Bringing up another target

Provide a platform configuration, startup and vector table, linker
layout, device drivers and matching CMake targets. Keep logical
`region_t` boundaries in bytes. With `USE_MPU`, supply a platform
`mpu_config_t` through `PORTABLE_MPU_CONFIG_HEADER` and encode permissions
when preparing tasks. Reject mappings that would grant extra access.

Ensure the initial stack, replacement path and switch assembly agree on
the exception frame and saved registers. Check these with the
[hardware harness](../tests/hardware/README.md) before enabling board I/O.

## Critical sections

[critical.c](../kernel/critical.c) nests interrupt masking and restores
the prior state. A single-core port supplies `pIRQ_Save` and `pIRQ_Restore`.
For multiple cores also supply `pGet_Core_Id` and set `KERNEL_CORE_COUNT`.
The shared implementation serializes outermost sections across cores.
