/* SPDX-License-Identifier: MIT
 * Re-align the legacy stack before calling original EABI C and preserve r9.
 */
.syntax unified
.thumb
.text
.align 2
.global ahv_console_tee_entry
.type ahv_console_tee_entry, %function
.thumb_func
ahv_console_tee_entry:
    push {r4, r9, lr}
    mov r4, sp
    bic r12, r4, #7
    mov sp, r12
    bl ahv_console_tee_putc
    mov sp, r4
    pop {r4, r9, pc}
.size ahv_console_tee_entry, .-ahv_console_tee_entry
