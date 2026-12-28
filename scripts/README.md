# Host tools

Run commands from the repository root. The firmware and [SDK](../sdk/README.md)
invoke the build helpers automatically.

| Tool | Purpose |
| --- | --- |
| [gen_export_symbols.py](gen_export_symbols.py) | Reads the linked ELF and an export list to produce a symbol object for external applications. |
| [check_loadable.py](check_loadable.py) | Checks whether an application defines local copies of exported API symbols. |
| [pack_enx.py](pack_enx.py) | Checks the entry point, section layout and payload length, then writes a little-endian ENX header and CRC. |
| [send_file_uart.py](send_file_uart.py) | Uploads a local file, optionally overriding its destination name. |
| [receive_file_uart.py](receive_file_uart.py) | Waits for firmware to send a file or requests a named file. |

See [file exchange](file_exchange/README.md) for wiring and commands.
Use `python3 scripts/pack_enx.py --help` to inspect required arguments.

## Continuous integration

[CI](../.github/workflows/CI.yml) runs these scripts in order.

```sh
./scripts/build_and_lint.sh
./scripts/run_tests.sh
```

**Both scripts use `build/`.** The first invokes CMake with `--fresh`,
builds the firmware and checks C and header files under `kernel/`,
`portable/`, `user/` and `util/` with `run-clang-tidy` and `clang-format-22`.
The second enables `BUILD_TESTING` and runs CTest. Its firmware starts
the device tests. Use the [separate build instructions](../tests/README.md)
to preserve a regular firmware cache. Python tests run separately.
