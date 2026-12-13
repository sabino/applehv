/* SPDX-License-Identifier: MIT
 * AArch32 EABI to measured 4A102 IOStorage completion action bridge.
 */
.syntax unified
.arm
.text
.align 2
.global ahv_legacy_storage_complete
.type ahv_legacy_storage_complete, %function
ahv_legacy_storage_complete:
    cmp r1, #0
    bxeq lr

    /* Save every EABI callee-saved register, including platform r9. */
    push {r4-r11, lr}
    sub sp, sp, #4

    mov r4, r1                  /* raw action pointer */
    mov r5, r0                  /* target */
    mov r6, r2                  /* parameter */
    mov r7, r3                  /* status */
    ldr r8, [sp, #40]           /* incoming EABI actual_lo */
    ldr r10, [sp, #44]          /* incoming EABI actual_hi */

    mov r0, r5
    mov r1, r6
    mov r2, r7
    mov r3, r8
    str r10, [sp]               /* legacy outgoing actual_hi */
    blx r4

    add sp, sp, #4
    pop {r4-r11, lr}
    bx lr
.size ahv_legacy_storage_complete, .-ahv_legacy_storage_complete
