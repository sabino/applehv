/* SPDX-License-Identifier: MIT
 * Original AArch32 Image entry with a returning MMC interrupt vector.
 */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40310000
    ldr r1, =vectors
    mcr p15, 0, r1, c12, c0, 0
    isb
    cps #0x12
    ldr sp, =0x40320000
    cps #0x13
    bl probe_main
park:
    wfe
    b park

.balign 32
vectors:
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b irq_entry
    b fault_entry

irq_entry:
    sub lr, lr, #4
    push {r0-r12, lr}
    bl irq_main
    pop {r0-r12, lr}
    subs pc, lr, #0

fault_entry:
    bl fault_main
    b park
