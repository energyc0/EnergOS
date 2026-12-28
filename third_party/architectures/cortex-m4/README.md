# Cortex-M4 HAL integration

The [dependency build](../../CMakeLists.txt) includes this directory's
[CMake file](CMakeLists.txt) when `CMAKE_SYSTEM_PROCESSOR` is `cortex-m4`.
The current configuration targets the STM32F4 family.

The `HAL` static library compiles STM32F4 HAL driver sources, filters
out template drivers and adds the CMSIS `system_stm32f4xx.c` system
initialization source. Its public include paths expose device headers,
CMSIS Core, HAL, BSP headers and the selected platform directory.

Review [stm32f4xx_hal_conf.h](../../../portable/stm32f411re/stm32f4xx_hal_conf.h)
for enabled modules. The EnergOS [startup code](../../../portable/stm32f411re/startup.c)
owns the vector table and reset handler. If CMSIS or HAL headers are
missing, check the [recursive submodule checkout](../../README.md)
and the [toolchain's device defines](../../../toolchain/README.md).
