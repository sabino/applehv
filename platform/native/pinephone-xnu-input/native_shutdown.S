/* SPDX-License-Identifier: MIT */
/* Preserve the exact checked BSD boot prologue after bounded PMIC cleanup.
 * This hook leaves the sealed recovery and IRQ watchdog modules untouched. */
.syntax unified
.thumb
.text
.thumb_func
.global ahv_input_shutdown_entry
ahv_input_shutdown_entry:
    push {r0-r3, r12, lr}
    blx ahv_native_power_shutdown
    pop {r0-r3, r12, lr}
    push {r4-r7, lr}
    mov r6, AHV_POWER_SHUTDOWN_SAVED_REGISTER
    ldr r12, =AHV_POWER_SHUTDOWN_RESUME
    bx r12
