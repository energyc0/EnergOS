#ifndef SPINLOCK_H
#define SPINLOCK_H

#include "typedefs.h"

/* Kernel synchronization primitives. */

eos_err_code_t Spinlock_Lock(spinlock_t* lck);
eos_err_code_t Spinlock_Unlock(spinlock_t* lck);

// Kernel-internal variants; use these instead of nesting a system call.
eos_err_code_t Kernel_Mutex_Lock(mutex_t* mtx);
eos_err_code_t Kernel_Mutex_Unlock(mutex_t* mtx);
eos_err_code_t Kernel_Mutex_Try_Lock(mutex_t* mtx);

eos_err_code_t Kernel_Semaphore_Counter_Take(semaphore_counter_t* sem);
eos_err_code_t Kernel_Semaphore_Counter_Give(semaphore_counter_t* sem);
eos_err_code_t Kernel_Semaphore_Binary_Take(semaphore_binary_t* sem);
eos_err_code_t Kernel_Semaphore_Binary_Give(semaphore_binary_t* sem);

eos_err_code_t Kernel_Event_Wait(event_t* evt, event_wait_bits_t mask,
                                 event_flag_bits_t wait_flags);
eos_err_code_t Kernel_Event_Signal(event_t* evt, event_wait_bits_t mask,
                                   event_signal_flag_bits_t signal_flags);
// Clear wait bits for event and return previous mask
event_wait_bits_t Kernel_Event_Clear_Bits(event_t* evt, event_wait_bits_t mask);

#endif