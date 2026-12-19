.syntax unified
.thumb

.section .text._start, "ax", %progbits
.global _start
.type _start, %function
.thumb_func
_start:
    bl main
