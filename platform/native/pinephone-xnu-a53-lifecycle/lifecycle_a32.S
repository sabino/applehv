/* SPDX-License-Identifier: MIT */
.syntax unified
.arm
.text
.balign 4
.global ahv_a53_cold_prepare
.type ahv_a53_cold_prepare,%function
ahv_a53_cold_prepare:
    mrs r1, cpsr
    ubfx r1, r1, #0, #10
    movw r2, #0x1d3           /* SVC ARM, little endian, A/I/F masked. */
    cmp r1, r2
    bne .Lcold_bad
    mrc p15,0,r1,c0,c0,0
    mov r2, r1, lsr #24
    cmp r2, #0x41
    bne .Lcold_bad
    ubfx r1, r1, #4, #12
    movw r2, #0xd03
    cmp r1, r2
    bne .Lcold_bad
    mrc p15,0,r0,c1,c0,0
    movw r2, #0x1005          /* M/C/I must already be off and clean. */
    tst r0, r2
    bne .Lcold_bad
    movw r2, #0x0182
    movt r2, #0x7218          /* A, ITD/SED, UWXN/WXN, EE, TRE/AFE, TE. */
    bic r0, r0, r2
    orr r0, r0, #0x20         /* CP15BEN; preserve architectural RES1. */
    dsb sy
    mcr p15,0,r0,c1,c0,0
    isb sy
    mov r1, #2               /* Short descriptors, N=2, PD0/PD1=0. */
    mcr p15,0,r1,c2,c0,2
    isb sy
    mov r1, #0
    mcr p15,0,r1,c8,c7,0
    mcr p15,0,r1,c7,c5,0
    dsb sy
    isb sy
    clrex
    mov r0, #0
    bx lr
.Lcold_bad:
    mvn r0, #0
    bx lr
.size ahv_a53_cold_prepare,.-ahv_a53_cold_prepare

.global ahv_a53_read_entry_sample
.type ahv_a53_read_entry_sample,%function
ahv_a53_read_entry_sample:
    mrc p15,0,r1,c0,c0,0
    str r1, [r0, #0]
    mrc p15,0,r1,c0,c0,5
    str r1, [r0, #4]
    mrs r1, cpsr
    str r1, [r0, #8]
    mrc p15,0,r1,c1,c0,0
    str r1, [r0, #12]
    mrc p15,0,r1,c0,c0,1
    str r1, [r0, #16]
    mrc p15,1,r1,c0,c0,1
    str r1, [r0, #20]
    mrc p15,0,r1,c2,c0,2
    str r1, [r0, #24]
    str sp, [r0, #28]
    bx lr
.size ahv_a53_read_entry_sample,.-ahv_a53_read_entry_sample

.global ahv_a53_read_runtime_sample
.type ahv_a53_read_runtime_sample,%function
ahv_a53_read_runtime_sample:
    mrc p15,0,r1,c0,c0,0
    str r1, [r0, #0]
    mrc p15,0,r1,c0,c0,5
    str r1, [r0, #4]
    mrc p15,0,r1,c1,c0,0
    str r1, [r0, #8]
    mrc p15,0,r1,c2,c0,2
    str r1, [r0, #12]
    bx lr
.size ahv_a53_read_runtime_sample,.-ahv_a53_read_runtime_sample

.global ahv_a53_wfi_idle
.type ahv_a53_wfi_idle,%function
ahv_a53_wfi_idle:
    dsb sy
    wfi
    isb sy
    bx lr
.size ahv_a53_wfi_idle,.-ahv_a53_wfi_idle

/* The guard is independently copyable. Its only relative branch remains
 * inside the guard; it has no pointer, literal pool, stack or data access. */
.section .text.ahv_a53_reject_legacy_resume,"ax",%progbits
.balign 4
.global ahv_a53_reject_legacy_resume
.global ahv_a53_reject_deep_sleep
.global ahv_a53_resume_guard_bytes
.type ahv_a53_reject_legacy_resume,%function
.type ahv_a53_reject_deep_sleep,%function
ahv_a53_reject_legacy_resume:
ahv_a53_reject_deep_sleep:
    cpsid if
    dsb sy
1:  wfe
    b 1b
.set ahv_a53_resume_guard_bytes,.-ahv_a53_reject_legacy_resume
.size ahv_a53_reject_legacy_resume,.-ahv_a53_reject_legacy_resume
.size ahv_a53_reject_deep_sleep,.-ahv_a53_reject_deep_sleep
