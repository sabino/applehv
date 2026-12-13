/* SPDX-License-Identifier: MIT
 * AArch32 access to the Cortex-A53 architected physical counter and timer.
 * The counter returns an AAPCS 64-bit value in r0 (low) and r1 (high).
 */
.syntax unified
.arm
.text

.global a53_timebase_frequency
.type a53_timebase_frequency, %function
a53_timebase_frequency:
    mrc p15, 0, r0, c14, c0, 0    /* CNTFRQ */
    bx lr

.global a53_timebase_read
.type a53_timebase_read, %function
a53_timebase_read:
    isb
    mrrc p15, 0, r0, r1, c14      /* CNTPCT */
    bx lr

.global a53_timer_arm
.type a53_timer_arm, %function
a53_timer_arm:
    mcr p15, 0, r0, c14, c2, 0    /* CNTP_TVAL */
    mov r1, #1
    mcr p15, 0, r1, c14, c2, 1    /* CNTP_CTL.ENABLE */
    isb
    bx lr

.global a53_timer_disarm
.type a53_timer_disarm, %function
a53_timer_disarm:
    mov r0, #0
    mcr p15, 0, r0, c14, c2, 1    /* CNTP_CTL */
    isb
    bx lr
