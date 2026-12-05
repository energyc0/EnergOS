#ifndef PORTABLE_IRQ_H
#define PORTABLE_IRQ_H

#include <stdint.h>

typedef uint32_t critical_state_t;

// Save the current IRQ state and disable interrupts
uint32_t pIRQ_Save(void);
// Restore the IRQ state to the given value
void pIRQ_Restore(uint32_t state);
// SMP ports must return a stable core index in [0, KERNEL_CORE_COUNT).
uint32_t pGet_Core_Id(void);

// Enter and leave a nestable kernel critical section. SMP ports must also
// exclude access from other cores while the outermost section is active.
critical_state_t Enter_Critical(void);
void Exit_Critical(critical_state_t state);

void pDisable_IRQ(void);
void pEnable_IRQ(void);

#endif
