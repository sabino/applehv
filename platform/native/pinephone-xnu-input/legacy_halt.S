/* SPDX-License-Identifier: MIT */
/* PEHaltRestart(0) is final halt; every other operation keeps the accepted
 * 4A102 dispatcher. No Apple instruction is copied into this adapter. */
.syntax unified
.thumb
.text
.thumb_func
.global ahv_legacy_halt_entry
ahv_legacy_halt_entry:
    cmp r0, #0
    bne 1f
    blx ahv_legacy_final_halt
    b ahv_legacy_halt_entry
1:  ldr r12, =0xc06d878d
    bx r12

#ifdef AHV_LEGACY_CAMERA_BOOT
/* Before stock BSD stops scheduling, enter the accepted camera/USB gate.
 * Its successful tail call re-enters _boot with exactly this owned LR.
 * No other recursive caller may bypass cleanup. This is kernel-side only. */
.thumb_func
.global ahv_legacy_bsd_entry
ahv_legacy_bsd_entry:
    push {r4, lr}
    ldr r4, =ahv_legacy_bsd_phase
    ldr r12, [r4]
    cmp r12, #0
    bne 4f
    mrs r12, cpsr
    tst r12, #0x80
    bne .Lcamera_return
    movs r12, #1
    str r12, [r4]
    ldr r12, =AHV_LEGACY_CAMERA_BOOT
    blx r12
.Lcamera_return:
    bl ahv_legacy_bsd_failed
4:  cmp r12, #1
    bne .Lcamera_return
    ldr r12, =.Lcamera_return + 1
    cmp lr, r12
    bne .Lcamera_return
    movs r12, #2
    str r12, [r4]
    pop {r4, lr}
    /* Original entry stack contract, expressed as original glue. Resume
     * after the eight-byte, hash-guarded stock prologue. */
    push {r4-r7, lr}
    mov r6, r8
    push {r6}
    add r7, sp, #16
    ldr r12, =0xc00fd595
    bx r12
.bss
.align 2
.global ahv_legacy_bsd_phase
ahv_legacy_bsd_phase: .space 4
.text
#endif

/* Freestanding compiler ABI for zeroed local result records. */
.thumb_func
.global __aeabi_memclr4
__aeabi_memclr4:
.thumb_func
.global __aeabi_memclr8
__aeabi_memclr8:
    cmp r1, #0
    beq 3f
    movs r2, #0
2:  strb r2, [r0], #1
    subs r1, #1
    bne 2b
3:  bx lr
