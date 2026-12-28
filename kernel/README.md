# Kernel

The [firmware target](CMakeLists.txt) links the scheduler, services and
[board port](../portable/stm32f411re/README.md). [main](energos.c) initializes
storage, schedules the startup tasks and sets up descriptors, UART and the
reaper before starting the scheduler.

## Task lifetime

[task.c](task.c) allocates task records from a fixed slab. The scheduler
selects ready tasks round-robin. SysTick requests a switch and PendSV
saves the outgoing PSP in `task_t.sp`. Keep this field at offset zero
when changing [task.h](task.h). The port restores the selected task's
MPU settings and privilege before returning to Thread mode.

`Task_Create_With_Region` takes TEXT, DATA and STACK descriptors in bytes.
Pass both TEXT and DATA as NULL to inherit them from a same-privilege
parent. A null STACK selects a separate static stack. A custom mapping
must cover its stack and reserve the guard immediately below it. A slot
task cannot assume that a static stack lies inside its slot RAM.

`Prepare_Task_Memory` keeps logical bounds for syscall validation and
precomputes the three hardware mappings for context switches.
`Task_Replace` selects built-in bounds or checks the published slot entry
and required privilege. Replacement preserves the TID and its waiters.
See the [caller contract](../user/README.md).

## Loading an ENX image

1. [syscall.c](syscall.c) validates the filename and writable result buffer.
   [executable.c](executable.c) copies the filename into a request from a
   two-entry pool, creates a privileged loader task and waits for it.
2. The loader locks the slot, checks occupancy and opens the file through
   [fd.c](fd.c). It validates the header, slot addresses, segment sizes,
   privileges, stack space and CRC before erasing internal Flash.
3. The loader maps the destination as writable, non-executable DATA.
   It seeks back to the payload and programs chunks of up to 256 bytes.
   Flash operations run inside critical sections.
4. After successful loading and close, the slot records its Thumb entry,
   flags and memory bounds. The loader publishes the result and releases
   the request. A failed program can leave partial bytes in Flash.
   Only a published entry is valid for execution.

The [SDK](../sdk/README.md) produces the file. The
[board tests](../tests/on_device/README.md) exercise error recovery and
optional physical programming.

## Blocking and cleanup

- [critical.c](critical.c) saves and restores IRQ state. Pair each entry
  with its matching exit, including error paths.
- [sync.c](sync.c) manages mutexes, semaphores and event wait queues.
  The embedded wait node identifies the event. Task waits use a separate
  target link so the scheduler can detect cycles.
- [reaper.c](reaper.c) processes faulted tasks after they leave their
  stacks. Detach waiters before recycling a task slot.
- [fd.c](fd.c) checks descriptor access and ownership. [uart_queue.c](uart_queue.c)
  handles queued console I/O. [resource_manager.c](resource_manager.c)
  tracks GPIO access. [file_rx_tx.c](file_rx_tx.c) implements the
  [file protocol](../scripts/file_exchange/README.md).

Changes to exported kernel functions also require reviewing
[api_exports.txt](api_exports.txt) and rebuilding dependent images.
