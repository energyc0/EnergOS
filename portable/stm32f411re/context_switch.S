.syntax unified
.thumb

.extern SVCall_Handler_C
.extern current_task

.thumb_func
.global PendSV_Handler
PendSV_Handler:
    mrs r0, psp
@ Save the current context
    stmdb r0!, {r4-r11, lr}
    
    ldr r2, =current_task
    ldr r1, [r2]
    str r0, [r1]

    bl Scheduler_Switch
    bl pSet_Current_Task_Context

    ldr r2, =current_task
    ldr r1, [r2]
    ldr r0, [r1]

@ Load user state
	ldmia r0!, {r4-r11, lr}

    msr psp, r0
@ Jump to user task
	bx lr

.thumb_func
.global SVC_Handler
SVC_Handler:
    tst lr, #4
    ite eq
    mrseq r0, msp
    mrsne r0, psp
    b SVC_Handler_C

#include "kernel/syscall_defs.h"

.thumb_func
.global pStart_First_Task
pStart_First_Task:
    ldr r0, =0xE000ED08 @ Read VTOR to get the end of stack
    ldr r0, [r0]
    ldr r0, [r0]
    msr msp, r0

    isb

    movs r0, #SYSCALL_JUMP_TASK @ Set the SVC number for Jump_Task
    svc #0 @ Call SVC handler to switch task

.thumb_func
.global pTask_Stack_Replace
pTask_Stack_Replace:
    @ r0 = stack_top
    @ r1 = entry
    @ r2 = param
    @ r3 = exit_handler

    msr psp, r0
    isb

    mov lr, r3
    mov r0, r2

    @ Enable interrupts
    cpsie i
    isb

    bx r1

.thumb_func
.global pJump_Task
pJump_Task:
    ldr r3, =current_task
    ldr r1, [r3]
    ldr r0, [r1]

    ldmia r0!, {r4-r11,lr}
    msr psp, r0

    @ clear mask (basepri = 0, primask = 0)
    mov r0, #0
    msr basepri, r0
    @ enable interrupts 
    cpsie i
    @ clear faultmask, so not only NMI intrrupts
    cpsie f

    isb

    bx lr
    