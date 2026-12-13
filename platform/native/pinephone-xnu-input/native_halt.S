/* SPDX-License-Identifier: MIT */
/* Only exact-build PEHaltRestart(0) selects native poweroff. Other operations
 * retain the verified existing CPU restart dispatcher without replaying any
 * Apple instructions. */
.syntax unified
.thumb
.text
.thumb_func
.global ahv_input_halt_entry
ahv_input_halt_entry:
    cmp r0, #0
    bne 1f
    blx ahv_native_poweroff
    b ahv_input_halt_entry
1:  ldr r12, =AHV_NATIVE_RESTART_ENTRY
    bx r12
