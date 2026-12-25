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
#include "user/task_privilege.h"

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
    @ r3 = privilege

    @ Create hardware exception frame
    sub r0, r0, #32

    str r2, [r0, #0]       @ R0 = param

    cmp r3, #T_USER
    ite eq
    ldreq r2, =Exit
    ldrne r2, =Kernel_Exit
    str r2, [r0, #20]      @ LR

    movs r3, #0
    str r3, [r0, #4]       @ R1
    str r3, [r0, #8]       @ R2
    str r3, [r0, #12]      @ R3
    str r3, [r0, #16]      @ R12

    bic r1, r1, #1
    str r1, [r0, #24]      @ PC = entry

    mov r3, #0x01000000
    str r3, [r0, #28]      @ xPSR

    @ Clear R4-R11
    sub r0, r0, #36
    movs r3, #0
    str r3, [r0, #0]       @ R4
    str r3, [r0, #4]       @ R5
    str r3, [r0, #8]       @ R6
    str r3, [r0, #12]      @ R7
    str r3, [r0, #16]      @ R8
    str r3, [r0, #20]      @ R9
    str r3, [r0, #24]      @ R10
    str r3, [r0, #28]      @ R11

    ldr r3, =0xFFFFFFFD
    str r3, [r0, #32]      @ EXC_RETURN

    @ Update current_task->sp
    ldr r1, =current_task
    ldr r1, [r1]
    str r0, [r1]

    ldr r0, =0xE000ED08 @ Read VTOR to get the end of stack
    ldr r0, [r0]
    ldr r0, [r0]
    msr msp, r0
    isb

    b pJump_Task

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
    