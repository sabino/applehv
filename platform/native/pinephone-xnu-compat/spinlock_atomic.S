/* SPDX-License-Identifier: MIT
 * Original ARM-state atomic-exchange lock helper. The integrator supplies
 * the existing contention/yield continuation in the final literal word.
 * r0 is an aligned, writable Normal-memory lock. r1/r2/r12 are scratch.
 * A nonzero previous value enters the existing slow path; zero returns.
 */
.syntax unified
.arm
.section .rodata.ahv_spinlock, "a"
.balign 4
.global ahv_spinlock_code
.global ahv_spinlock_code_end
ahv_spinlock_code:
    dmb sy
    mov r1, #1
1:  ldrex r2, [r0]
    strex r12, r1, [r0]
    cmp r12, #0
    bne 1b
    dmb sy
    cmp r2, #0
    bxeq lr
    ldr pc, [pc, #-4]
    .word 0
ahv_spinlock_code_end:
