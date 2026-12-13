/* SPDX-License-Identifier: MIT
 * Stock serial initialization is entered in ARM state. Keep that ABI and
 * interwork to the original Thumb C adapter inside the same code footprint.
 */
.syntax unified
.arm
.section .text.console_entry, "ax"
.global ios6_console_entry
.type ios6_console_entry, %function
ios6_console_entry:
    ldr pc, [pc, #-4]
    .word ios6_serial_init
