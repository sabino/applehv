/* SPDX-License-Identifier: MIT; original no-firmware QEMU fixture. */
.section .text.boot,"ax"
.global _start
_start:
    msr daifset,#15
    msr hcr_el2,xzr
    msr hstr_el2,xzr
    mov x0,#0x33ff
    msr cptr_el2,x0
    ldr x0,=el2_vectors
    msr vbar_el2,x0
    ldr x0,=0x00c50838
    msr sctlr_el1,x0
    mov x0,#0x1d3
    msr spsr_el2,x0
    mov x0,#0x40200000
    msr elr_el2,x0
    isb
    eret
.balign 2048
el2_vectors:
.rept 16
    b fail
    .balign 128
.endr
fail:
    mov x1,#0x09000000
    mov w2,#'!'
    str w2,[x1]
    b fail
