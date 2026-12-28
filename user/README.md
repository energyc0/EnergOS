# User API

Include [syscall.h](syscall.h) for task and file operations, [sync.h](sync.h)
for synchronization, [io.h](io.h) for console helpers and
[resource_manager.h](resource_manager.h) for GPIO. The
[export list](api_exports.txt) defines which symbols a standalone image
can import from the firmware.

## Create, load and replace

`Create` starts a separate user task and returns zero on failure.
`Load_Task` loads an image without executing it. On failure it returns
a negative error and leaves the output entry unchanged.

```c
#include "user/syscall.h"

void Run_Example(void *param) {
  (void)param;
  task_entry_t entry;
  if (Load_Task("example.enx", LOAD_SLOT0, &entry) != EOS_ERR_OK) return;
  Execute("example", entry, 0, T_USER);
  // Only a failed replacement reaches this point.
}
```

Call `Execute` from Thread mode on PSP with interrupts enabled.
A kernel caller may drop privileges. A user caller cannot elevate them.
The kernel copies the name and reinitializes the stack. Any object passed
through `param` must remain alive and accessible under the new mappings.
Returning from the entry calls `Exit` or `Kernel_Exit`.

Release mutexes and return semaphore permits before replacement. The TID
survives, so a held mutex still has the same owner. `Wait(tid)` waits for
termination and cleanup across replacements. It returns `EOS_ERR_OK` on
completion, `EOS_ERR_INVALID_ARGUMENT` for zero or self, `EOS_ERR_BUSY`
for a wait cycle and `EOS_ERR_NO_ENTRY` for an unknown TID.

## Buffers and services

- Pass readable sources in the current TEXT, shared API or accessible
  DATA region. Destinations must fit entirely inside writable DATA and
  avoid the stack guard. Check for errors and partial transfers.
  `Read` and `Write` return `size_t`, so negative errors appear as large
  unsigned values. Check the result before advancing a buffer pointer.
- Initialize synchronization objects with the macros in [typedefs.h](typedefs.h).
  A mutex acquisition returning `S_DEADTASK` transfers ownership to the
  caller. Repair the protected state before unlocking.
- Acquire GPIO access before configuration and release the handle when
  done. See [the device tests](../tests/on_device/user_tests.c) for examples.

## System call ABI

[syscall.c](syscall.c) and [sync.c](sync.c) call the
[port transport](../portable/stm32f411re/syscall.c). Register r0 carries
the syscall number and result. Arguments occupy r1, r2, r3 and r12.
Keep [numbers](syscall_defs.h), wrappers, [dispatch](../kernel/syscall.c)
and both sides of the [tests](../tests/README.md) consistent.
