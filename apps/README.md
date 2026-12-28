# Built-in applications

[APPS](CMakeLists.txt) links these programs into the main firmware.
[The linker script](../portable/stm32f411re/stm32f411re.ld) places application
code and constants in user Flash. Static user tasks share the lower 40 KiB
of user RAM, including their separate stacks.

## What runs at boot

[main](../kernel/energos.c) starts the file transfer service, DMA task,
task replacement demo and [Executer](executer.c). The replacement demo
runs `Task_Exec1 → Task_Exec2 → Printer`. It passes a null argument to
[Printer](printer.c), which explains the `msg_and_time is NULL` message.

Executer calls `Load_Task` with the [configured filename](executer.h) and
`LOAD_SLOT0`. On success it passes the returned entry to `Execute`.
A load failure prints the error code. A message after `Execute` means
replacement failed. See the [example](../example/README.md) to supply the file.

## Optional tasks

| Source | Behavior when scheduled |
| --- | --- |
| [shell.c](shell.c) | Provides `help`, `echo`, `ts` and `zombie` commands. |
| [file_opener.c](file_opener.c) | Reads and increments the binary counter in `boot_count`. |
| [bad_task.c](bad_task.c) | Deliberately attempts a null write or deep recursion to test faults. |

To add a built-in task, register its source in [CMake](CMakeLists.txt),
expose a `void entry(void *param)` function and schedule it from the
kernel or an existing [user task](../user/README.md). Keep arguments
alive until the task has finished using them. Building a source file
alone does not schedule it.
