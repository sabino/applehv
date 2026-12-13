/* SPDX-License-Identifier: MIT
 * Qualified, post-drain A64 reset. The EL1 caller must already have armed
 * the two-second whole-system safety net. This route does not invoke the
 * firmware SMC dispatcher that stalls on the physical 7E18 handoff.
 */
#ifndef AHV_EL2_RESET_TIMER_BASE
#define AHV_EL2_RESET_TIMER_BASE 0x01c20c00
#endif
.section .text,"ax",%progbits
.global ahv_el2_a32_reset
.type ahv_el2_a32_reset,%function
ahv_el2_a32_reset:
    mrs x1,esr_el2
    and w1,w1,#0xfe00ffff
    movz w2,#0x5253
    movk w2,#0x4a00,lsl #16
    cmp w1,w2
    b.ne ahv_el2_reset_unexpected
    mrs x1,spsr_el2
    and w1,w1,#0x1f
    cmp w1,#0x13
    b.ne ahv_el2_reset_unexpected
    movz w2,#0x5652
    movk w2,#0x4148,lsl #16
    cmp w0,w2
    b.ne ahv_el2_reset_unexpected

    movz x1,#(AHV_EL2_RESET_TIMER_BASE & 0xffff)
    movk x1,#(AHV_EL2_RESET_TIMER_BASE >> 16),lsl #16
    ldr w2,[x1,#0xb4]
    and w2,w2,#3
    cmp w2,#1
    b.ne ahv_el2_reset_unexpected
    ldr w2,[x1,#0xb8]
    mov w3,#0xf1
    and w4,w2,w3
    cmp w4,#0x21          /* Require the caller's armed two-second net. */
    b.ne ahv_el2_reset_unexpected
    bic w2,w2,w3
    mov w3,#0x11
    orr w2,w2,w3        /* Actual reset request: one second, enabled. */
    str w2,[x1,#0xb8]    /* Preserve unrelated MODE bits and CFG. */
    movz w2,#0x14af      /* Mandatory restart key and counter reload. */
    str w2,[x1,#0xb0]
    dsb sy
.global ahv_el2_reset_unexpected
ahv_el2_reset_unexpected:
    wfe
    b ahv_el2_reset_unexpected
.size ahv_el2_a32_reset,.-ahv_el2_a32_reset
