/* SPDX-License-Identifier: MIT
 * Original root-child write restriction. Enter with B.W, never BL.
 * Supply the reviewed CPP header from applehv.partition_policy and link the
 * absolute Thumb continuation symbol ahv_partition_policy_resume separately.
 */
.syntax unified
.thumb
.section .text.ahv_partition_policy, "ax", %progbits
.balign 4
.global ahv_partition_policy_entry
.type ahv_partition_policy_entry, %function
.thumb_func
ahv_partition_policy_entry:
    /* The legacy caller may be four-byte aligned. Keep its exact stack base
     * independently of a temporary, eight-byte aligned AAPCS C-call frame.
     */
    push.w {r0-r3, r12, lr}
    mov r12, sp
    mrs r2, apsr
    sub.w sp, sp, #16
    mov r3, sp
    bic.w r3, r3, #7
    mov sp, r3
    str r12, [sp, #0]
    str r2, [sp, #4]

    mov r1, AHV_PARTITION_WRITABLE_REGISTER
    ldr r0, [r12, #(24 + AHV_PARTITION_ID_STACK_OFFSET)]
    bl ahv_partition_policy_writable
    ldr r3, [sp, #0]
    str r0, [r3, #(24 + AHV_PARTITION_WRITABLE_STACK_OFFSET)]
    ldr r2, [sp, #4]
    mov sp, r3
    msr apsr_nzcvqg, r2
    pop.w {r0-r3, r12, lr}

    /* Preserve the stock assignment's register and flag effects. The policy
     * changes only the writable stack argument, never the neighboring fields.
     */
#if AHV_PARTITION_REPLAY_SETS_FLAGS
    adds AHV_PARTITION_REPLAY_DESTINATION, AHV_PARTITION_REPLAY_SOURCE, #0
#else
    mov AHV_PARTITION_REPLAY_DESTINATION, AHV_PARTITION_REPLAY_SOURCE
#endif
    ldr.w pc, .Lpartition_resume
.balign 4
.Lpartition_resume:
    .word ahv_partition_policy_resume
.size ahv_partition_policy_entry, .-ahv_partition_policy_entry
