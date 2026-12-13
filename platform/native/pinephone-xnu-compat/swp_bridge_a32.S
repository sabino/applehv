/* SPDX-License-Identifier: MIT; original common exception-call bridge. */
.syntax unified
.arch armv8-a
.arm
.text
.balign 4
.global ahv_swp_bridge_entry
.type ahv_swp_bridge_entry,%function
ahv_swp_bridge_entry:
    /* Legacy callers need not arrive with an 8-byte aligned SP. Preserve
     * the exact original stack and r9 while giving C an aligned stack. */
    push {r0-r4, r12, lr}
    mov r4, sp
    bic sp, sp, #7
    ldr r1, =ahv_swp_binding
    bl ahv_swp_dispatch
    cmp r0, #1
    beq .Lreturn
    cmp r0, #2
    beq .Labort
    mov sp, r4
    pop {r0-r4, r12, lr}
    ldr r12, =ahv_swp_binding
    ldr r12, [r12]
    ldr r12, [r12, #8]
    bx r12
.Labort:
    mov sp, r4
    pop {r0-r4, r12, lr}
    mov r1, #4
    ldr r12, =ahv_swp_binding
    ldr r12, [r12]
    ldr r12, [r12, #12]
    bx r12
.Lreturn:
    mov sp, r4
    pop {r0-r4, r12, pc}
.size ahv_swp_bridge_entry,.-ahv_swp_bridge_entry
.section .note.GNU-stack,"",%progbits
