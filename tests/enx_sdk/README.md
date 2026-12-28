# SDK image fixtures

This standalone [CMake project](CMakeLists.txt) links [image.c](image.c)
twice to exercise the [SDK](../../sdk/README.md) across two privilege
profiles. Build the ordinary firmware in `build/` first, then run these
commands from the repository root.

```sh
cmake -S tests/enx_sdk -B build/enx-sdk \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DUSER_API_SYMBOLS="$PWD/build/generated/user_api_symbols.o" \
  -DKERNEL_API_SYMBOLS="$PWD/build/generated/kernel_api_symbols.o"
cmake --build build/enx-sdk
arm-none-eabi-objdump -h build/enx-sdk/user_image.elf
```

| Output | Privilege | Slot |
| --- | --- | --- |
| `user_image.enx` | USER | USER1 |
| `kernel_image.enx` | PRIV | USER2 |

The fixture references initialized storage, an uninitialized array and
`Get_Tid`. Inspect the ELF section sizes alongside the
[ENX fields](../../sdk/portable/stm32f411re/README.md). Building checks
linkage and packing only. It does not execute the images or verify RAM
initialization. The [default launcher](../../apps/executer.c) expects USER0.
