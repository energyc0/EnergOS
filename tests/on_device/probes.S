#include "user/syscall_defs.h"
#include "memory_map.h"

.syntax unified
.thumb

// r0 = input, r1 = output, r2 = optional timer handshake.
// Preserve the caller's ABI while exposing all eight saved registers to PendSV.
.section .text.Device_Check_Registers, "ax", %progbits
.global Device_Check_Registers
.type Device_Check_Registers, %function
.thumb_func
Device_Check_Registers:
    push {r1, r4-r11, lr}
    ldmia r0, {r4-r11}
    cbz r2, .Lyield
    // Publish only after loading all registers. No SVC or kernel call can
    // schedule the peer between this store and its acknowledgement.
    movs r3, #1
    str r3, [r2]
.Lwait:
    ldr r3, [r2]
    cmp r3, #2
    bne .Lwait
    b .Lcheck
.Lyield:
    movs r0, #SYSCALL_YIELD
    svc 0
.Lcheck:
    ldr r1, [sp]
    stmia r1, {r4-r11}
    pop {r1, r4-r11, pc}
.size Device_Check_Registers, . - Device_Check_Registers

// Copied into an ENX file. All code and string references are PC-relative.
// The final four bytes form a separate DATA chunk after 256 bytes of TEXT.
.section .rodata.device_slot, "a", %progbits
.balign 4
.global device_slot_image
.type device_slot_image, %object
device_slot_image:
    mov r4, r0
    ldr r5, .Lram
    movs r6, #1
    str r6, [r5, #4]
    mrs r0, control
    and r0, r0, #3
    cmp r0, #3
    bne .Lexit
    ldr r0, .Ltop
    cmp sp, r0
    bne .Lexit
    movs r0, #SYSCALL_YIELD
    svc 0
    movs r0, #SYSCALL_GET_TID
    svc 0
    cmp r0, r4
    bne .Lexit

    movs r6, #2
    str r6, [r5, #4]
    movs r0, #SYSCALL_OPEN
    adr r1, .Lpath
    movs r2, #1              // FS_O_READ
    svc 0
    cmp r0, #3
    blt .Lexit
    mov r7, r0

    // A read into the guard must fail before consuming bytes from the file.
    movs r6, #3
    str r6, [r5, #4]
    movs r0, #SYSCALL_READ
    mov r1, r7
    add.w r2, r5, #256
    movs r3, #1
    svc 0
    cmn r0, #7               // EOS_ERR_FAULT
    bne .Lexit

    movs r6, #4
    str r6, [r5, #4]
    sub sp, #8
    movs r0, #SYSCALL_READ
    mov r1, r7
    mov r2, sp
    movs r3, #3
    svc 0
    ldr r1, [sp]
    add sp, #8
    cmp r0, #3
    bne .Lexit
    ubfx r1, r1, #0, #24
    ldr r2, .Labc
    cmp r1, r2
    bne .Lexit
    movs r0, #SYSCALL_CLOSE
    mov r1, r7
    svc 0
    cmp r0, #0
    bne .Lexit

    movs r6, #5
    str r6, [r5, #4]
    movs r0, #SYSCALL_WRITE
    movs r1, #1              // FD_STDOUT
    adr r2, .Lmessage
    movs r3, #(.Lend - .Lmessage)
    svc 0
    cmp r0, #(.Lend - .Lmessage)
    bne .Lexit
    str r4, [r5, #8]
    movs r6, #0
    str r6, [r5, #4]
.Lexit:
    bx lr
.balign 4
.Lram: .word ENERGOS_USER0_RAM_BASE
.Ltop: .word ENERGOS_USER0_RAM_BASE + 512 + 2048
.Labc: .word 0x00636261
.Lpath: .asciz "/device"
.balign 4
.Lmessage: .ascii "RUN USER0 file OK\r\n"
.Lend:
    .space 256 - (. - device_slot_image), 0xa5
    .word 0x12345678
.size device_slot_image, . - device_slot_image
