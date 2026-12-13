/* SPDX-License-Identifier: MIT
 * Bounded AArch32 diagnostic entered by the existing EL2 Image wrapper.
 */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40310000
    bl probe_main
1:
    wfe
    b 1b
