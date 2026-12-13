/* SPDX-License-Identifier: MIT; original QEMU-only A53 CPU test entry. */
.section .text.boot, "ax"
.global _start
_start:
    msr daifset, #15
    msr hcr_el2, xzr
    ldr x0, =el2_vectors
    msr vbar_el2, x0
    mov x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    mov x0, #0x1d3
    msr spsr_el2, x0
    mov x0, #0x40200000
    msr elr_el2, x0
    isb
    eret
.balign 2048
el2_vectors:
.rept 16
    b fail
    .balign 128
.endr
fail:
    ldr x0, =message
    mov x1, #0x9000000
1:  ldrb w2, [x0], #1
    cbz w2, 2f
    str w2, [x1]
    b 1b
2:  b 2b
message: .asciz "SPINLOCK_CPU_EL2_FAIL\n"
