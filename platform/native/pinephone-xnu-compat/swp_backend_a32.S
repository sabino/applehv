/* SPDX-License-Identifier: MIT; original bounded A53 SWP primitives. */
.syntax unified
.arch armv8-a
.arm
.text
.balign 4
.global ahv_swp_mask_if
.type ahv_swp_mask_if,%function
ahv_swp_mask_if:
    mrs r0, cpsr
    cpsid if
    isb
    bx lr
.size ahv_swp_mask_if,.-ahv_swp_mask_if

.global ahv_swp_restore_if
.type ahv_swp_restore_if,%function
ahv_swp_restore_if:
    mrs r1, cpsr
    bic r1, r1, #0xc0
    and r0, r0, #0xc0
    orr r1, r1, r0
    msr cpsr_c, r1
    isb
    bx lr
.size ahv_swp_restore_if,.-ahv_swp_restore_if

.global ahv_swp_translate_user
.type ahv_swp_translate_user,%function
ahv_swp_translate_user:
    cmp r1, #0
    beq 1f
    mcr p15, 0, r0, c7, c8, 3 /* ATS1CUW */
    b 2f
1:  mcr p15, 0, r0, c7, c8, 2 /* ATS1CUR */
2:  isb
    mrc p15, 0, r0, c7, c4, 0 /* PAR */
    bx lr
.size ahv_swp_translate_user,.-ahv_swp_translate_user

.global ahv_swp_exclusive
.type ahv_swp_exclusive,%function
ahv_swp_exclusive:
    push {r4-r7, lr}
    ldr r7, [sp, #20] /* attempts pointer, fifth AAPCS argument */
    mov r5, #0
    dmb ish
    cmp r2, #1
    beq .Lbyte
.Lword:
    ldrex r6, [r0]
#ifdef AHV_SWP_PROBE_FORCE_RETRY
    clrex /* Original probe variant only; absent from production pair. */
#endif
    strex r12, r1, [r0]
    add r5, r5, #1
    cmp r12, #0
    beq .Lsuccess
    cmp r5, #16
    blo .Lword
    b .Lretry
.Lbyte:
    ldrexb r6, [r0]
#ifdef AHV_SWP_PROBE_FORCE_RETRY
    clrex
#endif
    strexb r12, r1, [r0]
    add r5, r5, #1
    cmp r12, #0
    beq .Lsuccess
    cmp r5, #16
    blo .Lbyte
.Lretry:
    clrex
    dmb ish
    str r5, [r7]
    mov r0, #1
    pop {r4-r7, pc}
.Lsuccess:
    dmb ish
    str r6, [r3]
    str r5, [r7]
    mov r0, #0
    pop {r4-r7, pc}
.size ahv_swp_exclusive,.-ahv_swp_exclusive
.section .note.GNU-stack,"",%progbits
