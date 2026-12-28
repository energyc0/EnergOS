# External dependencies

[.gitmodules](../.gitmodules) declares the vendor repositories. Use the
revisions recorded by the EnergOS checkout. The configured GitHub URLs
use SSH, so ensure Git can access them.

```sh
git submodule status --recursive
git submodule update --init --recursive
```

Run these commands from the repository root on a fresh checkout. A
leading minus in the status output means a submodule is uninitialized.
A plus indicates a different revision. Inspect local changes before
updating an existing checkout.

| Dependency | Integration |
| --- | --- |
| STM32CubeF4 | [Cortex-M4 CMake configuration](architectures/cortex-m4/README.md) supplies the HAL and CMSIS device headers. |
| LittleFS | [CMake](CMakeLists.txt) compiles `lfs.c` and `lfs_util.c` into `LFS` and force-includes [lfs_config.h](lfs_config.h). |

The local LittleFS configuration disables dynamic allocation, assertions
and diagnostic output. The [middleware](../middleware/README.md) supplies
file buffers and the [board backend](../portable/stm32f411re/lfs_port.c)
supplies block buffers. Keep project-specific configuration in this
repository so updating a vendor checkout does not discard it.
