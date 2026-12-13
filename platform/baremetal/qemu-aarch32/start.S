/* SPDX-License-Identifier: MIT */
.section .text.boot, "ax"
.global _start
_start:
    msr daifset, #0xf
    msr spsel, #1
    ldr x0, =__stack_top
    mov sp, x0
    bl boot_main
1:  wfe
    b 1b

.global enter_a32
enter_a32:
    /* x0 selects normal (0) or deliberate unexpected-fault (1) test. */
    mov x1, #0x1d3                /* AArch32 SVC, A/I/F masked, ARM state */
    msr spsr_el2, x1
    mov x1, #0x40200000
    msr elr_el2, x1
    isb
    eret

.balign 2048
.global el2_vectors
el2_vectors:
.macro vector offset
    mov x0, #\offset
    b exception
    .balign 128
.endm
    vector 0x000
    vector 0x080
    vector 0x100
    vector 0x180
    vector 0x200
    vector 0x280
    vector 0x300
    vector 0x380
    vector 0x400
    vector 0x480
    vector 0x500
    vector 0x580
    vector 0x600
    vector 0x680
    vector 0x700
    vector 0x780
exception:
    mrs x1, esr_el2
    mrs x2, elr_el2
    mrs x3, spsr_el2
    b report_exception             /* terminal report; never resumes EL1 */
