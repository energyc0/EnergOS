#ifndef REAPER_H
#define REAPER_H

#include "task.h"

// Create the kernel reaper task. Call once before the scheduler starts.
void Reaper_Task_Init(void);

// Queue a zombie task for delayed release. Must be synchronized. Safe to call
// from a fault handler or from a critical section.
void Reaper_Task_Enqueue(task_t* task);

#endif
