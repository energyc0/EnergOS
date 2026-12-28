# Loadable application SDK

The SDK links an application against addresses exported by a specific
firmware build. Build the [firmware](../README.md) first. Use a separate
CMake project for the application, as in [example](../example/README.md).

## Define an image

For an application directory next to `sdk/`, use this minimal project.

```cmake
cmake_minimum_required(VERSION 3.31)
project(my_app C ASM)
add_executable(my_app.elf main.c)
add_subdirectory(../sdk "${CMAKE_BINARY_DIR}/sdk")
energos_add_loadable_program(my_app.elf USER USER0)
```

Choose `USER` for the public API or `PRIV` for a privileged image that
also imports kernel symbols. A user caller cannot load a privileged
image. Select USER0, USER1 or USER2 at link time and request the matching
slot at runtime. Each slot creates its own CMake library target.

## Keep the firmware and application together

[SDK configuration](CMakeLists.txt) defaults to `build/generated/` under
the repository root. Set `USER_API_SYMBOLS` and `KERNEL_API_SYMBOLS` to
absolute paths when using another build tree. The firmware exports
[user](../user/api_exports.txt) and [kernel](../kernel/api_exports.txt)
symbols into separate object files. Rebuild the application whenever
firmware changes can move those addresses.

The [STM32 backend](portable/stm32f411re/README.md) generates the linker
script and startup library. The [build scripts](../scripts/README.md)
check for duplicate API definitions, emit a binary and pack the ENX.
Keep the ELF for debugging and send the ENX to the device.

Use the [SDK fixtures](../tests/enx_sdk/README.md) to check both privilege
profiles and nonempty DATA and BSS sections.
