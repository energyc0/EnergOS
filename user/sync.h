#ifndef USER_SYNC_H
#define USER_SYNC_H

#include <stdint.h>

#include "kernel/typedefs.h"

sync_result_t Mutex_Lock(mutex_t* mtx);
sync_result_t Mutex_Unlock(mutex_t* mtx);
// Returns 1 if the mutex was successfully locked, 0 otherwise
sync_result_t Mutex_Try_Lock(mutex_t* mtx);

sync_result_t Semaphore_Counter_Take(semaphore_counter_t* sem);
sync_result_t Semaphore_Counter_Give(semaphore_counter_t* sem);
sync_result_t Semaphore_Binary_Take(semaphore_binary_t* sem);
sync_result_t Semaphore_Binary_Give(semaphore_binary_t* sem);

sync_result_t Event_Wait(event_t* evt, event_wait_bits_t mask,
                         event_flag_bits_t wait_flags);
sync_result_t Event_Signal(event_t* evt, event_wait_bits_t mask,
                           event_signal_flag_bits_t signal_flags);
// On success, stores the event's previous bit mask in previous_mask.
sync_result_t Event_Clear_Bits(event_t* evt, event_wait_bits_t mask,
                               event_wait_bits_t* previous_mask);

#endif