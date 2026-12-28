# QEMU test harness

[The parent build](../CMakeLists.txt) creates one freestanding executable
per suite. It starts `qemu-system-arm` with `netduinoplus2`, a Cortex-M4
CPU and semihosting. Use the [test commands](../README.md) to reproduce
the environment.

## Choose a test boundary

- [test_support.h](test_support.h) uses semihosting to print assertions and
  terminate QEMU with a status. Physical board tests use a separate
  [UART implementation](../on_device/test_support.h).
- [test_port.c](test_port.c) dispatches a captured exception frame to
  the handler registered with `Test_Port_Set_SVC_Handler`. The frame
  layout is in [test_port.h](test_port.h).
- [qemu_port.c](qemu_port.c) supplies stubs for scheduler unit tests.
  It requires `ENERGOS_QEMU` and traps on actual task replacement.
  Use `sync_tests` for successful replacement through exception return.
- [STM32-specific tests](stm32f411re/README.md) exercise port code and the
  syscall transport. Use [the board suite](../on_device/README.md) to
  verify physical Flash programming and UART output.

When adding a suite, register it with `add_qemu_test`. Use `NO_USER` or
`NO_PORT_LIB` when the suite supplies its own implementations. Check the
link command for missing definitions before investigating runtime faults.
