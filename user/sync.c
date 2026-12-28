#include "sync.h"

#include <stdint.h>

#include "user/syscall_defs.h"
#include "user/syscall_internal.h"

sync_result_t Mutex_Lock(mutex_t* mtx) {
  return pSystem_Call_Arg1(SYSCALL_MUTEX_LOCK, (uintptr_t)mtx);
}
sync_result_t Mutex_Unlock(mutex_t* mtx) {
  return pSystem_Call_Arg1(SYSCALL_MUTEX_UNLOCK, (uintptr_t)mtx);
}
sync_result_t Mutex_Try_Lock(mutex_t* mtx) {
  return (int)pSystem_Call_Arg1(SYSCALL_MUTEX_TRY_LOCK, (uintptr_t)mtx);
}

sync_result_t Semaphore_Counter_Take(semaphore_counter_t* sem) {
  return pSystem_Call_Arg1(SYSCALL_SEMAPHORE_TAKE, (uintptr_t)sem);
}

sync_result_t Semaphore_Counter_Give(semaphore_counter_t* sem) {
  return pSystem_Call_Arg1(SYSCALL_SEMAPHORE_GIVE, (uintptr_t)sem);
}

sync_result_t Semaphore_Binary_Take(semaphore_binary_t* sem) {
  return pSystem_Call_Arg1(SYSCALL_SEMAPHORE_TAKE, (uintptr_t)sem);
}

sync_result_t Semaphore_Binary_Give(semaphore_binary_t* sem) {
  return pSystem_Call_Arg1(SYSCALL_SEMAPHORE_GIVE, (uintptr_t)sem);
}

sync_result_t Event_Wait(event_t* evt, event_wait_bits_t mask,
                         event_flag_bits_t wait_flags) {
  return pSystem_Call_Arg3(SYSCALL_EVENT_WAIT, (uintptr_t)evt, mask,
                           wait_flags);
}

sync_result_t Event_Signal(event_t* evt, event_wait_bits_t mask,
                           event_signal_flag_bits_t signal_flags) {
  return pSystem_Call_Arg3(SYSCALL_EVENT_SIGNAL, (uintptr_t)evt, mask,
                           signal_flags);
}

sync_result_t Event_Clear_Bits(event_t* evt, event_wait_bits_t mask,
                               event_wait_bits_t* previous_mask) {
  return pSystem_Call_Arg3(SYSCALL_EVENT_CLEAR_BITS, (uintptr_t)evt, mask,
                           (uintptr_t)previous_mask);
}