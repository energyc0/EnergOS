#ifndef SPINLOCK_H
#define SPINLOCK_H

#include "typedefs.h"

/* Kernel synchronization primitives. */

sync_result_t Spinlock_Lock(spinlock_t* lck);
sync_result_t Spinlock_Unlock(spinlock_t* lck);

// Kernel-internal variants; use these instead of nesting a system call.
sync_result_t Kernel_Mutex_Lock(mutex_t* mtx);
sync_result_t Kernel_Mutex_Unlock(mutex_t* mtx);
sync_result_t Kernel_Mutex_Try_Lock(mutex_t* mtx);

sync_result_t Kernel_Semaphore_Counter_Take(semaphore_counter_t* sem);
sync_result_t Kernel_Semaphore_Counter_Give(semaphore_counter_t* sem);
sync_result_t Kernel_Semaphore_Binary_Take(semaphore_binary_t* sem);
sync_result_t Kernel_Semaphore_Binary_Give(semaphore_binary_t* sem);

sync_result_t Kernel_Event_Wait(event_t* evt, event_wait_bits_t mask,
                                event_flag_bits_t wait_flags);
sync_result_t Kernel_Event_Signal(event_t* evt, event_wait_bits_t mask,
                                  event_signal_flag_bits_t signal_flags);
// Clear wait bits for event and return previous mask
event_wait_bits_t Kernel_Event_Clear_Bits(event_t* evt, event_wait_bits_t mask);

#endif