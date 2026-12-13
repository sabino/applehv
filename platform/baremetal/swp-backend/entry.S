/* SPDX-License-Identifier: MIT; original no-firmware A53 probe entry. */
.section .text.boot,"ax"
.global _start
_start:
    msr daifset, #15
    msr hcr_el2, xzr
    msr hstr_el2, xzr
    mov x0, #0x33ff
    msr cptr_el2, x0
    ldr x0, =el2_vectors
    msr vbar_el2, x0
    mov x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    ldr x0, =0x00c50838
    msr sctlr_el1, x0
    mov x0, #0x40300000
    bl ahv_a53_capture_el2_receipt
    cbnz x0, el2_fail
    mov x0, #0x1d3
    msr spsr_el2, x0
    mov x0, #0x40200000
    msr elr_el2, x0
    isb
    eret
.balign 2048
el2_vectors:
.rept 16
    b el2_fail
    .balign 128
.endr
el2_fail:
    ldr x0, =message
    mov x1, #0x09000000
1:  ldrb w2, [x0], #1
    cbz w2, 2f
    str w2, [x1]
    b 1b
2:  b 2b
message: .asciz "SWP_BACKEND_EL2_FAIL\n"
