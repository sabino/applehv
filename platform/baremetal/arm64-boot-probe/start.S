/* SPDX-License-Identifier: MIT */
.section .text.boot, "ax"
.global _image_start
_image_start:
    b _start
    nop
    .quad 0x80000                  /* AArch64 Image text_offset */
    .quad __image_end - _image_start
    .quad 8                        /* position-independent placement */
    .quad 0
    .quad 0
    .quad 0
    .ascii "ARM\x64"
    .long 0

.global _start
_start:
    msr daifset, #0xf
    mrs x1, mpidr_el1
    and x1, x1, #0xff
    cbnz x1, park
    mov x19, x0                    /* preserve bootloader FDT pointer */
    adr x1, stack_top
    mov sp, x1
    mov x0, x19
    bl probe_main
park:
    wfe
    b park

.section .data, "aw"
.balign 16
    .space 4096
stack_top:
