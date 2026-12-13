/* SPDX-License-Identifier: MIT
 * AArch32 FEL SRAM return probe for PinePhone v1.2a.
 * Caller-visible registers r4-r11, sp and lr are preserved. No stack is used.
 * Only PD18/PD19/PD20 pin mode and data bits are modified.
 */
    .syntax unified
    .arm
    .section .text.entry, "ax", %progbits
    .balign 4
    .global _start
    .type _start, %function
_start:
    /* A64 PIO PD_CFG2: PD18/19/20 use function nibbles at bits 8/12/16.
     * Function 1 selects GPIO output; retain all other pin modes. */
    ldr r0, =0x01c20874
    ldr r1, [r0]
    ldr r2, =0x000fff00
    bic r1, r1, r2
    ldr r2, =0x00011100
    orr r1, r1, r2
    str r1, [r0]

    /* PD_DAT: blue PD20 on, red PD19 and green PD18 off. */
    add r0, r0, #8
    ldr r1, [r0]
    ldr r2, =0x001c0000
    bic r1, r1, r2
    orr r1, r1, #0x00100000
    str r1, [r0]
    dsb sy

    /* Bounded iteration count, not a calibrated wall-clock delay. */
    ldr r2, =0x00400000
1:
    subs r2, r2, #1
    bne 1b

    /* Blue off, red on. Keep green off; retain all other PD data bits. */
    ldr r1, [r0]
    ldr r2, =0x001c0000
    bic r1, r1, r2
    orr r1, r1, #0x00080000
    str r1, [r0]
    dsb sy
    mov r0, #0
    bx lr
    .ltorg
    .size _start, . - _start
