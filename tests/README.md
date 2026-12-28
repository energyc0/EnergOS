# Testing EnergOS

Run commands from the repository root. The [build prerequisites](../README.md)
include GNU Arm Embedded GCC and Python 3. Install `qemu-system-arm` for
the C suites. Keep regular firmware and test firmware in separate build
directories because `BUILD_TESTING=ON` changes the board entry path.

## QEMU

```sh
cmake -S . -B build-test -DCMAKE_TOOLCHAIN_FILE="$PWD/toolchain/stm32f411re.cmake" \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DBUILD_TESTING=ON
cmake --build build-test
ctest --test-dir build-test/tests --output-on-failure --timeout 20
```

[CMakeLists.txt](CMakeLists.txt) registers the suites explicitly.
Use `ctest --test-dir build-test/tests -N` to see the configured list.
A source file in this directory only runs if a target includes it.

| Question | Suites |
| --- | --- |
| Do tasks inherit regions and preserve state across replacement? | `task_tests`, `sync_tests` |
| Are syscall arguments, access checks and registers correct? | `user_syscall_tests`, `syscall_handler_tests`, `stm32_svc_register_tests` |
| Does the port prepare the expected stack and MPU state? | `port_tests` |
| Do the loader and SDK handle images and return correctly? | `enx_loader_tests`, `sdk_entry_tests`, `sdk_empty_entry_tests` |
| Are file handles, storage and buffers managed correctly? | `fd_tests`, `fs_tests`, `slab_tests`, `ring_buffer_tests`, `util_tests` |

To isolate the loader, build and run only its target.

```sh
cmake --build build-test --target enx_loader_tests
ctest --test-dir build-test/tests -R '^enx_loader_tests$' --output-on-failure --timeout 20
```

See the [QEMU harness](hardware/README.md) for startup and stub selection.

## Host and board checks

```sh
python3 -B -m unittest discover -s tests -p 'test_*.py'
```

The Python tests check ENX packing and both serial transfer directions.
The [SDK fixtures](enx_sdk/README.md) build separately. Follow the
[on-device guide](on_device/README.md) for real interrupts, MPU and Flash.
CTest does not flash the MCU. A successful board run ends with
`ENERGOS TESTS PASS` on USART2.
