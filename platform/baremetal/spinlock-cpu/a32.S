/* SPDX-License-Identifier: MIT
 * Original EL0 helper/ABI/fault controls, no Apple code or physical MMIO.
 * Sections use the legacy short-descriptor AP regime, Normal WB RAM and
 * a Device-mapped QEMU PL011. A53 MMU/cache assumptions are explicit.
 */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40510000
    ldr r0, =vectors
    mcr p15, 0, r0, c12, c0, 0
    ldr r0, =0x40400000
    mov r1, #0
    mov r2, #4096
1:  str r1, [r0], #4
    subs r2, r2, #1
    bne 1b
    ldr r0, =0x40400000
    ldr r1, =0x40010c0e /* AP=11, S=1, TEX=000 C=B=1: Normal WB */
    mov r2, #0x400
    movw r3, #0x407
2:  str r1, [r0, r2, lsl #2]
    add r1, r1, #0x100000
    add r2, r2, #1
    cmp r2, r3
    blo 2b
    /* User read-only RAM for the store-fault control. */
    ldr r1, =0x4061080e
    mov r2, #0x406
    str r1, [r0, r2, lsl #2]
    ldr r1, =0x09000c02 /* Device, AP=11, no XN needed by this probe */
    mov r2, #0x90
    str r1, [r0, r2, lsl #2]
    /* Copy the exact production template and supply our own continuation. */
    ldr r1, =ahv_spinlock_code
    ldr r2, =0x40208000
    mov r3, #11
3:  ldr r4, [r1], #4
    str r4, [r2], #4
    subs r3, r3, #1
    bne 3b
    ldr r1, =yield_continuation
    str r1, [r2, #-4]
#if NEGATIVE_CONTROL
    ldr r1, =0xe7f000f0 /* Deliberate unexpected Undefined, never resumed. */
    ldr r2, =0x40208000
    str r1, [r2]
#endif
    mov r1, #0
    ldr r2, =0x40500000
    str r1, [r2]
    str r1, [r2, #4]
    ldr r2, =0x40600000
    str r1, [r2]
    dsb sy
    mcr p15, 0, r0, c2, c0, 0
    mcr p15, 0, r0, c2, c0, 1
    mov r1, #0
    mcr p15, 0, r1, c2, c0, 2
    mov r1, #1
    mcr p15, 0, r1, c3, c0, 0
    mov r1, #0
    mcr p15, 0, r1, c8, c7, 0
    dsb sy
    isb
    mrc p15, 0, r1, c1, c0, 0
    bic r1, r1, #0x30000000 /* AFE/TRE off, legacy AP/TEX rules */
    orr r1, r1, #0x1000
    orr r1, r1, #5 /* MMU and D-cache on */
    mcr p15, 0, r1, c1, c0, 0
    isb
    ldr r0, =user_start
    mov r1, #0x1d0 /* User ARM mode with interrupt masks inherited */
    msr spsr_cxsf, r1
    movs pc, r0

user_start:
    ldr sp, =0x40508000
    mrs r1, cpsr
    and r1, r1, #0x1f
    cmp r1, #0x10
    bne unexpected
    mov r4, #4
    mov r5, #5
    mov r6, #6
    mov r7, #7
    mov r8, #8
    mov r9, #9
    mov r10, #10
    mov r11, #11
    ldr r0, =0x40500000
    ldr r3, =0x40208000
    blx r3
    ldr r1, =0x40500000
    cmp r0, r1
    bne unexpected
    cmp r2, #0
    bne unexpected
    ldr r1, [r0]
    cmp r1, #1
    bne unexpected
    cmp r4, #4
    cmpeq r5, #5
    cmpeq r6, #6
    cmpeq r7, #7
    cmpeq r8, #8
    cmpeq r9, #9
    cmpeq r10, #10
    cmpeq r11, #11
    bne unexpected
    ldr r1, =0x40508000
    cmp sp, r1
    bne unexpected
    ldr r0, =fast_pass
    bl print
    ldr r0, =abi_pass
    bl print

    /* Nonzero exchange must write one, visit the supplied yield stub once,
     * then retry and acquire after that stub releases the lock. */
    ldr r0, =0x40500000
    mov r1, #42
    str r1, [r0]
    ldr r3, =0x40208000
    blx r3
    ldr r1, [r0]
    cmp r1, #1
    ldreq r1, [r0, #4]
    cmpeq r1, #1
    cmpeq r2, #0
    bne unexpected
    ldr r0, =slow_pass
    bl print

    /* STREX must fail after CLREX without changing the word. */
    ldr r0, =0x40500000
    ldrex r1, [r0]
    clrex
    mov r2, #99
    strex r3, r2, [r0]
    cmp r3, #1
    ldreq r3, [r0]
    cmpeq r3, #1
    bne unexpected
    ldr r0, =exclusive_pass
    bl print

    mov r8, #0
    ldr r0, =0x40800000 /* deliberately unmapped */
    ldr r10, =unmapped_return
    ldr r3, =0x40208000
    blx r3
    b unexpected
unmapped_return:
    cmp r8, #1
    bne unexpected
    ldr r0, =unmapped_pass
    bl print
    ldr r0, =0x40600000 /* user read-only */
    ldr r10, =readonly_return
    ldr r3, =0x40208000
    blx r3
    b unexpected
readonly_return:
    cmp r8, #2
    bne unexpected
    ldr r0, =0x40600000
    ldr r1, [r0]
    cmp r1, #0
    bne unexpected
    ldr r0, =readonly_pass
    bl print
    ldr r0, =final_pass
    bl print
    b terminal

yield_continuation:
    cmp r2, #42
    bne unexpected
    ldr r3, [r0]
    cmp r3, #1
    bne unexpected
    ldr r3, [r0, #4]
    add r3, r3, #1
    str r3, [r0, #4]
    mov r3, #0
    str r3, [r0]
    dmb sy
    ldr pc, =0x40208000

.balign 32
vectors:
    b unexpected
    b unexpected
    b unexpected
    b unexpected
    b abort
    b unexpected
    b unexpected
    b unexpected
abort:
    mrs r1, spsr
    and r1, r1, #0x1f
    cmp r1, #0x10
    bne unexpected
    mrc p15, 0, r1, c6, c0, 0
    cmp r1, r0
    bne unexpected
    sub r1, lr, #8
    ldr r2, =0x40208008 /* LDREX or STREX in exact copied helper only */
    cmp r1, r2
    addne r2, r2, #4
    cmpne r1, r2
    bne unexpected
    ldr r1, =0x40800000
    cmp r0, r1
    ldreq r1, =unmapped_return
    beq 4f
    ldr r1, =0x40600000
    cmp r0, r1
    bne unexpected
    ldr r1, =readonly_return
4:  cmp r10, r1
    bne unexpected
    add r8, r8, #1
    clrex
    movs pc, r10

unexpected:
    ldr r0, =final_fail
    bl print
terminal:
    b terminal
print:
    ldr r1, =0x09000000
5:  ldrb r2, [r0], #1
    cmp r2, #0
    bxeq lr
    str r2, [r1]
    b 5b
.section .rodata, "a"
fast_pass: .asciz "FAST_ACQUIRE_PASS\n"
abi_pass: .asciz "CALLEE_REGISTERS_PASS\n"
slow_pass: .asciz "CONTENDED_EXCHANGE_PASS\n"
exclusive_pass: .asciz "CLEARED_EXCLUSIVE_FAILS_PASS\n"
unmapped_pass: .asciz "UNMAPPED_FAULT_PASS\n"
readonly_pass: .asciz "READONLY_FAULT_PASS\n"
final_pass: .asciz "SPINLOCK_CPU_A32_USER_PASS\nQEMU_TCG_ONLY_NO_APPLE_NO_PHYSICAL_EXECUTION\n"
final_fail: .asciz "SPINLOCK_CPU_FAIL\n"
