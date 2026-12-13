/* SPDX-License-Identifier: MIT
 * Optional AArch64 entry marker for the FEL reset64 watchdog experiment.
 * The PD18/19/20 RMW sequence matches the already-run AArch32 FEL LED probe.
 * Blue PD20 remains on until whole-system watchdog reset. No stack or calls.
 */
.section .text.entry, "ax", %progbits
.p2align 2
.global _start
.type _start, %function
_start:
    /* PD_CFG2 at 0x01c20874: set only PD18/19/20 mode nibbles to output. */
    ldr x0, =0x01c20874
    ldr w1, [x0]
    ldr w2, =0x000fff00
    bic w1, w1, w2
    ldr w2, =0x00011100
    orr w1, w1, w2
    str w1, [x0]

    /* PD_DAT at +8: blue PD20 on; green PD18 and red PD19 off. */
    add x0, x0, #8
    ldr w1, [x0]
    ldr w2, =0x001c0000
    bic w1, w1, w2
    orr w1, w1, #0x00100000
    str w1, [x0]
    dsb sy

1:
    wfe
    b 1b
    .ltorg
.size _start, . - _start
