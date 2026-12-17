#include "sync.h"

#include <stdatomic.h>

#include "kernel/typedefs.h"
#include "portable/irq.h"
#include "portable/scheduler.h"
#include "task.h"
#include "user/typedefs.h"

typedef struct mutex_impl {
  // Owner TID. 0 means the mutex is free. TIDs are assigned monotonically and
  // never reused, so a stale owner can still be recognised after its task slot
  // has been freed and reused by a new task.
  tid_t owner_tid;
  event_t event;
} mutex_impl_t;

typedef struct spinlock_impl {
  atomic_flag locked;
  _Atomic(tid_t) owner_tid;
  uint32_t irq_state;
} spinlock_impl_t;

typedef struct semaphore_impl {
  atomic_int value;
  atomic_int limit;
  event_t event;
} semaphore_impl_t;

typedef struct event_impl {
  event_wait_bits_t mask;
  list_t* wait_head;
  list_t* wait_tail;
} event_impl_t;

#define GET_MUTEX_IMPL(mtx) (mutex_impl_t*)(mtx)
#define GET_EVENT_IMPL(event) ((event_impl_t*)(event))
#define SYNC_EVENT_AVAILABLE (1u << 0)

_Static_assert(sizeof(mutex_impl_t) <= sizeof(mutex_t),
               "mutex storage is too small for its implementation");
_Static_assert(_Alignof(mutex_t) >= _Alignof(mutex_impl_t),
               "mutex storage is not aligned for its implementation");
_Static_assert(sizeof(spinlock_impl_t) <= sizeof(spinlock_t),
               "spinlock storage is too small for its implementation");
_Static_assert(_Alignof(spinlock_t) >= _Alignof(spinlock_impl_t),
               "spinlock storage is not aligned for its implementation");
_Static_assert(sizeof(semaphore_impl_t) <= sizeof(semaphore_counter_t),
               "semaphore storage is too small for its implementation");
_Static_assert(_Alignof(semaphore_counter_t) >= _Alignof(semaphore_impl_t),
               "semaphore storage is not aligned for its implementation");
_Static_assert(sizeof(event_impl_t) <= sizeof(event_t),
               "event storage is too small for its implementation");
_Static_assert(_Alignof(event_t) >= _Alignof(event_impl_t),
               "event storage is not aligned for its implementation");

// Adds the task into the event queue, set its state to T_BLOCKED
static void Event_Enqueue(event_impl_t* event, task_t* task,
                          event_wait_bits_t wait_mask,
                          event_flag_bits_t wait_flags) {
  task->wait_node.value = task;
  task->wait_node.next = 0;
  task->wait_event = (event_t*)event;
  task->wait_mask = wait_mask;
  task->wait_flags = wait_flags;

  if (event->wait_tail) {
    event->wait_tail->next = &task->wait_node;
  } else {
    event->wait_head = &task->wait_node;
  }
  event->wait_tail = &task->wait_node;
  task->state = T_BLOCKED;
}

// Detaches a task from its event wait queue. Used when a blocked task is
// deleted, so the reaper cannot free a slot still referenced by an event.
void Event_Remove_Task(task_t* task) {
  if (task == 0 || task->wait_event == 0) return;

  event_impl_t* event = GET_EVENT_IMPL(task->wait_event);
  list_t* previous = 0;
  list_t* node = event->wait_head;
  while (node != 0 && node != &task->wait_node) {
    previous = node;
    node = node->next;
  }

  if (node != 0) {
    if (previous != 0) {
      previous->next = node->next;
    } else {
      event->wait_head = node->next;
    }
    if (event->wait_tail == node) event->wait_tail = previous;
  }

  task->wait_node.value = 0;
  task->wait_node.next = 0;
  task->wait_event = 0;
  task->wait_mask = 0;
  task->wait_flags = EVENT_FLAG_NONE;
}

// Releases the tasks from the queue according to the flags.
// If flag EVENT_SIGNAL_FLAG_WAKE_ONE is set, returns awakened task,
// otherwise return NULL.
static task_t* Event_Signal(event_impl_t* event, event_wait_bits_t wait_bits,
                            event_signal_flag_bits_t signal_flags) {
  event->mask |= wait_bits;
  event_wait_bits_t new_mask = event->mask;

  list_t* previous = 0;
  list_t* node = event->wait_head;
  task_t* ret = 0;
  while (node) {
    task_t* task = node->value;
    list_t* next = node->next;
    event_wait_bits_t bits = task->wait_mask & event->mask;
    if (bits == task->wait_mask ||
        (IS_EVENT_FLAG_WAIT_ANY(task->wait_flags) && bits > 0)) {
      if (IS_EVENT_FLAG_CLEAR_WAKE(task->wait_flags))
        new_mask &= ~task->wait_mask;
      if (previous) {
        previous->next = node->next;
      } else {
        event->wait_head = node->next;
      }
      if (event->wait_tail == node) event->wait_tail = previous;

      task->wait_node.value = 0;
      task->wait_node.next = 0;
      task->wait_event = 0;
      task->wait_mask = 0;
      task->wait_flags = EVENT_FLAG_NONE;
      task->state = T_READY;
      if (IS_EVENT_SIGNAL_FLAG_WAKE_ONE(signal_flags)) {
        ret = task;
        break;
      }
      node = next;
    } else {
      previous = node;
      node = next;
    }
  }
  event->mask = new_mask;
  return ret;
}

static event_wait_bits_t Event_Clear_Bits(event_impl_t* event,
                                          event_wait_bits_t bits) {
  event_flag_bits_t prev_bits = event->mask;
  event->mask &= ~bits;
  return prev_bits;
}

sync_result_t Kernel_Event_Wait(event_t* evt, event_wait_bits_t mask,
                                event_flag_bits_t flags) {
  if (!evt || mask == 0) return S_INVALID_ARGUMENT;
  critical_state_t state = Enter_Critical();
  event_impl_t* impl = GET_EVENT_IMPL(evt);
  event_flag_bits_t bits = impl->mask & mask;
  if (bits == mask || (IS_EVENT_FLAG_WAIT_ANY(flags) && bits > 0)) {
    if (IS_EVENT_FLAG_CLEAR_WAKE(flags)) impl->mask &= ~mask;
    Exit_Critical(state);
    return S_SUCCESS;
  }

  task_t* task = Get_Current_Task();
  Event_Enqueue(impl, task, mask, flags);
  Exit_Critical(state);
  pPend_Task_Switch();
  return S_SUCCESS;
}

sync_result_t Kernel_Event_Signal(event_t* evt, event_wait_bits_t mask,
                                  event_signal_flag_bits_t signal_flags) {
  if (!evt || mask == 0) return S_INVALID_ARGUMENT;
  critical_state_t state = Enter_Critical();
  event_impl_t* impl = GET_EVENT_IMPL(evt);
  Event_Signal(impl, mask, signal_flags);
  Exit_Critical(state);
  return S_SUCCESS;
}

event_wait_bits_t Kernel_Event_Clear_Bits(event_t* evt,
                                          event_wait_bits_t mask) {
  if (!evt) return 0;
  critical_state_t state = Enter_Critical();
  event_wait_bits_t prev_bits = Event_Clear_Bits(GET_EVENT_IMPL(evt), mask);
  Exit_Critical(state);
  return prev_bits;
}

sync_result_t Spinlock_Lock(spinlock_t* lck) {
  if (lck == 0) return S_INVALID_ARGUMENT;
  spinlock_impl_t* impl = (spinlock_impl_t*)lck;
  uint32_t irq_state = pIRQ_Save();
  tid_t task_tid = Get_Current_Tid();
  if (task_tid != 0 && atomic_load_explicit(&impl->owner_tid,
                                            memory_order_relaxed) == task_tid) {
    pIRQ_Restore(irq_state);
    return S_REENTER;
  }
  while (
      atomic_flag_test_and_set_explicit(&impl->locked, memory_order_acquire));
  atomic_store_explicit(&impl->owner_tid, task_tid, memory_order_relaxed);
  impl->irq_state = irq_state;
  return S_SUCCESS;
}

sync_result_t Spinlock_Unlock(spinlock_t* lck) {
  if (lck == 0) return S_INVALID_ARGUMENT;
  spinlock_impl_t* impl = (spinlock_impl_t*)lck;
  uint32_t irq_state = pIRQ_Save();
  tid_t task_tid = Get_Current_Tid();
  if (task_tid == 0 || atomic_load_explicit(&impl->owner_tid,
                                            memory_order_relaxed) != task_tid) {
    pIRQ_Restore(irq_state);
    return S_NOT_OWNER;
  }
  uint32_t lock_irq_state = impl->irq_state;
  atomic_store_explicit(&impl->owner_tid, 0, memory_order_relaxed);
  atomic_flag_clear_explicit(&impl->locked, memory_order_release);
  pIRQ_Restore(lock_irq_state);
  return S_SUCCESS;
}

sync_result_t Kernel_Mutex_Lock(mutex_t* mtx) {
  if (mtx == 0) return S_INVALID_ARGUMENT;
  critical_state_t state = Enter_Critical();
  task_t* task = Get_Current_Task();
  if (task == 0) {
    Exit_Critical(state);
    return S_INVALID_ARGUMENT;
  }
  tid_t task_tid = task->tid;
  mutex_impl_t* impl = GET_MUTEX_IMPL(mtx);

  if (impl->owner_tid == 0) {
    impl->owner_tid = task_tid;
    Exit_Critical(state);
    return S_SUCCESS;
  }

  if (impl->owner_tid == task_tid) {
    Exit_Critical(state);
    return S_REENTER;
  }
  if (Is_Owner_Gone(impl->owner_tid)) {
    // The owner is gone (for example a task killed by a memory fault). Take
    // the mutex over and report S_DEADTASK so the caller can recover whatever
    // resource the dead owner left behind.
    impl->owner_tid = task_tid;
    Exit_Critical(state);
    return S_DEADTASK;
  }

  Event_Enqueue(GET_EVENT_IMPL(&impl->event), task, SYNC_EVENT_AVAILABLE,
                EVENT_FLAG_NONE);
  Exit_Critical(state);
  pPend_Task_Switch();
  return S_SUCCESS;
}

sync_result_t Kernel_Mutex_Unlock(mutex_t* mtx) {
  if (mtx == 0) return S_INVALID_ARGUMENT;
  critical_state_t state = Enter_Critical();
  mutex_impl_t* impl = GET_MUTEX_IMPL(mtx);
  tid_t task_tid = Get_Current_Tid();
  sync_result_t res;
  if (task_tid != 0 && impl->owner_tid == task_tid) {
    task_t* awakened_task =
        Event_Signal(GET_EVENT_IMPL(&impl->event), SYNC_EVENT_AVAILABLE,
                     EVENT_SIGNAL_FLAG_WAKE_ONE);
    if (awakened_task) {
      impl->owner_tid = awakened_task->tid;
    } else {
      impl->owner_tid = 0;
      Event_Clear_Bits(GET_EVENT_IMPL(&impl->event), SYNC_EVENT_AVAILABLE);
    }
    res = S_SUCCESS;
  } else {
    res = S_NOT_OWNER;
  }
  Exit_Critical(state);
  return res;
}

sync_result_t Kernel_Mutex_Try_Lock(mutex_t* mtx) {
  if (mtx == 0) return S_INVALID_ARGUMENT;
  critical_state_t state = Enter_Critical();
  mutex_impl_t* impl = GET_MUTEX_IMPL(mtx);
  tid_t task_tid = Get_Current_Tid();

  if (impl->owner_tid == 0) {
    impl->owner_tid = task_tid;
    Exit_Critical(state);
    return S_SUCCESS;
  }
  if (impl->owner_tid == task_tid) {
    Exit_Critical(state);
    return S_REENTER;
  }
  if (Is_Owner_Gone(impl->owner_tid)) {
    // Same recovery as Kernel_Mutex_Lock: hand ownership to the caller.
    impl->owner_tid = task_tid;
    Exit_Critical(state);
    return S_DEADTASK;
  }
  Exit_Critical(state);
  return S_BUSY;
}

sync_result_t Kernel_Semaphore_Counter_Take(semaphore_counter_t* sem) {
  if (sem == 0) return S_INVALID_ARGUMENT;
  semaphore_impl_t* impl = (semaphore_impl_t*)sem;

  critical_state_t state = Enter_Critical();
  task_t* task = Get_Current_Task();
  int32_t value = atomic_load(&impl->value);

  if (value > 0) {
    atomic_fetch_sub(&impl->value, 1);
    if (value == 1)
      Event_Clear_Bits(GET_EVENT_IMPL(&impl->event), SYNC_EVENT_AVAILABLE);
    Exit_Critical(state);
    return S_SUCCESS;
  }

  Event_Enqueue(GET_EVENT_IMPL(&impl->event), task, SYNC_EVENT_AVAILABLE,
                EVENT_FLAG_NONE);
  Exit_Critical(state);
  pPend_Task_Switch();

  return S_SUCCESS;
}

sync_result_t Kernel_Semaphore_Counter_Give(semaphore_counter_t* sem) {
  if (sem == 0) return S_INVALID_ARGUMENT;
  semaphore_impl_t* impl = (semaphore_impl_t*)sem;

  critical_state_t state = Enter_Critical();
  int32_t value = atomic_load(&impl->value);
  int32_t limit = atomic_load(&impl->limit);

  if (value < limit &&
      !Event_Signal(GET_EVENT_IMPL(&impl->event), SYNC_EVENT_AVAILABLE,
                    EVENT_SIGNAL_FLAG_WAKE_ONE)) {
    atomic_store(&impl->value, value + 1);
  }

  Exit_Critical(state);
  return S_SUCCESS;
}

sync_result_t Kernel_Semaphore_Binary_Take(semaphore_binary_t* sem) {
  return Kernel_Semaphore_Counter_Take(sem);
}

sync_result_t Kernel_Semaphore_Binary_Give(semaphore_binary_t* sem) {
  return Kernel_Semaphore_Counter_Give(sem);
}