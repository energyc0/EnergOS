# Run the USER0 example

[example.c](example.c) prints `Hello, World!` and appends
`Hello from file!` followed by a newline to `example.txt`. It runs as a
user task loaded by the firmware's [Executer](../apps/executer.c).

## Build a matching image

From the repository root, build the [normal firmware](../README.md) in
`build/` with `BUILD_TESTING=OFF`. Then run

```sh
cmake -S example -B build/example \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DUSER_API_SYMBOLS="$PWD/build/generated/user_api_symbols.o" \
  -DKERNEL_API_SYMBOLS="$PWD/build/generated/kernel_api_symbols.o"
cmake --build build/example
```

[CMake](CMakeLists.txt) requests `USER USER0`. Keep `example.elf` for
debugging and `example.elf.bin` for inspecting the payload. Transfer
`example.enx`, which includes the [loader header](../sdk/portable/stm32f411re/README.md).

## Upload and verify

1. Flash the matching firmware and let it boot. Connect the
   [file UART](../scripts/file_exchange/README.md) and install pyserial.
2. Send the image to the running file service.

   ```sh
   python3 scripts/send_file_uart.py --port /dev/ttyUSB0 build/example/example.enx
   ```

3. Open USART2 with `cmake --build build --target minicom` and press
   RESET. The launcher reads the file from external storage and rewrites
   USER0 in internal Flash. Each successful run appends another line.
4. Read back the file over USART1.

   ```sh
   python3 scripts/receive_file_uart.py --port /dev/ttyUSB0 \
     --request example.txt --output build/example/received.txt
   cat build/example/received.txt
   ```

If loading fails, check the exact filename, the selected slot and the
error in [typedefs.h](../user/typedefs.h). After changing the firmware,
relink the example against its new symbols and upload the new ENX.
