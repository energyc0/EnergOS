# Cortex-M4 startup and port tests

These files adapt the STM32F411RE port to the [QEMU harness](../README.md).
[startup.S](startup.S) supplies a vector table and initializes DATA and
BSS before entering the test. [sync_startup.S](sync_startup.S) supplies
the scheduler suite's exception path.

The [test linker script](stm32f411re.ld) reserves a test slot at
`0x08008000` and places static user storage at the user RAM boundary.
It provides default linker symbols that individual suites can override.
Use the [board map](../../../portable/stm32f411re/README.md) for actual
device programming.

| Suite | Checks |
| --- | --- |
| [port_tests](port_tests.c) | MPU encoding and access modes, temporary DATA mapping, stack frames, interrupt masks and task privilege changes |
| [stm32_svc_register_tests](stm32_svc_register_tests.c) | Captures r0–r3 and r12 in the SVC frame and writes a return value to stacked r0 |
| [sync_tests](../../sync_tests.c) | Runs context switches and task replacement with production assembly and MPU code |

After building [the tests](../../README.md), run these together from the
repository root.

```sh
ctest --test-dir build-test/tests --output-on-failure --timeout 20 \
  -R '^(port_tests|stm32_svc_register_tests|sync_tests)$'
```
