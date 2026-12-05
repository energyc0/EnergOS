#include "portable/irq.h"

#include <stdatomic.h>

#include "kernel/kassert.h"
#include "portable/kernel_config.h"

#if KERNEL_CORE_COUNT < 1
#error "KERNEL_CORE_COUNT must be at least one"
#endif

#if KERNEL_CORE_COUNT > 1
static atomic_flag critical_lock = ATOMIC_FLAG_INIT;
static uint32_t critical_depth[KERNEL_CORE_COUNT];
#endif

critical_state_t Enter_Critical(void) {
  critical_state_t state = pIRQ_Save();
#if KERNEL_CORE_COUNT > 1
  uint32_t core_id = pGet_Core_Id();
  kassert(core_id < KERNEL_CORE_COUNT);
  if (critical_depth[core_id]++ == 0) {
    while (atomic_flag_test_and_set_explicit(&critical_lock,
                                             memory_order_acquire)) {
    }
  }
#endif
  return state;
}

void Exit_Critical(critical_state_t state) {
#if KERNEL_CORE_COUNT > 1
  uint32_t core_id = pGet_Core_Id();
  kassert(core_id < KERNEL_CORE_COUNT);
  kassert(critical_depth[core_id] > 0);
  if (--critical_depth[core_id] == 0) {
    atomic_flag_clear_explicit(&critical_lock, memory_order_release);
  }
#endif
  pIRQ_Restore(state);
}
