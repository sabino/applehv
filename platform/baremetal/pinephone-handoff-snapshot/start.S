/* SPDX-License-Identifier: MIT */
.section .text.boot, "ax"
.global _image_start
_image_start:
    b ahv_trial_watchdog_entry
    nop
    .quad 0x80000
    .quad __image_end - _image_start
    .quad 8
    .quad 0
    .quad 0
    .quad 0
    .ascii "ARM\x64"
    .long 0
.global ahv_trial_initializer_resume
ahv_trial_initializer_resume:
    msr daifset, #0xf
    mrs x1, mpidr_el1
    and x1, x1, #0xff
    cbnz x1, park
    mov x19, x0
    adr x1, stack_top
    mov sp, x1
    mov x0, x19
    bl probe_main
park:
    wfe
    b park
.section .data, "aw"
.balign 16
    .space 8192
stack_top:
