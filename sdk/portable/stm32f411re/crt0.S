.syntax unified
.thumb

.section .text._start, "ax", %progbits
.global _start
.type _start, %function
.thumb_func
_start:
    @ Preserve the task argument in r0 and the exit address in lr.
    ldr r1, =__data_load_start__
    ldr r2, =__data_start__
    ldr r3, =__data_end__
.Lcopy_data:
    cmp r2, r3
    bhs .Linit_bss
    ldr r12, [r1], #4
    str r12, [r2], #4
    b .Lcopy_data

.Linit_bss:
    ldr r2, =__bss_start__
    ldr r3, =__bss_end__
    movs r1, #0
.Lclear_bss:
    cmp r2, r3
    bhs .Lmain
    str r1, [r2], #4
    b .Lclear_bss

.Lmain:
    b main
.size _start, . - _start
