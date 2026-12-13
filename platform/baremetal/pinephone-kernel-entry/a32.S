/* SPDX-License-Identifier: MIT
 * Original AArch32 handoff diagnostic. QEMU loads the private Mach-O separately.
 * No Apple instructions or replacement hardware behavior live in this file.
 */
#ifndef BOOTARGS_PHYS
#error BOOTARGS_PHYS must be supplied by the runner
#endif
#ifndef KERNEL_ENTRY_PHYS
#error KERNEL_ENTRY_PHYS must be supplied by the runner
#endif
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40310000
    ldr r0, =BOOTARGS_PHYS
    ldr r1, =KERNEL_ENTRY_PHYS
    bx r1
1:  wfe
    b 1b
