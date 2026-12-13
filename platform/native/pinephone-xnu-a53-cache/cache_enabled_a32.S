/* SPDX-License-Identifier: MIT
 * Cortex-A53 AArch32 EL1 whole data-cache clean or clean+invalidate.
 * Separate from cache_a32.c: this entry is safe when the D-cache is ON.
 * No calls or ordinary memory writes occur during the maintenance loops.
 */
.syntax unified
.arm
.text
.balign 4
.global ahv_a53_clean_all_enabled
.type ahv_a53_clean_all_enabled, %function
ahv_a53_clean_all_enabled:
    mov r0, #1                    /* Same walker, clean-only maintenance. */
    b .Lcache_main
.size ahv_a53_clean_all_enabled, .-ahv_a53_clean_all_enabled

.global ahv_a53_clean_invalidate_all_enabled
.type ahv_a53_clean_invalidate_all_enabled, %function
ahv_a53_clean_invalidate_all_enabled:
    mov r0, #0                    /* Existing entry retains CISW semantics. */
.Lcache_main:
    /* Preserve every caller register except r0, which returns status.
     * The stack is written only before maintenance starts and read only
     * after its final DSB. The entry stack must be eight-byte aligned.
     */
    stmdb sp!, {r1-r12, lr}
    mrs r1, cpsr
    str r1, [sp, #-4]!
    cpsid if
    mrc p15, 2, r1, c0, c0, 0       /* CSSELR */
    str r1, [sp, #-4]!
    dsb sy

    mrc p15, 0, r1, c0, c0, 0       /* MIDR */
    mov r5, r1, lsr #24
    cmp r5, #0x41                   /* Arm implementer */
    bne .Lunsupported
    ubfx r5, r1, #4, #12
    movw r6, #0x0d03                /* Cortex-A53 part */
    cmp r5, r6
    bne .Lunsupported

    mrc p15, 1, r2, c0, c0, 1       /* CLIDR */
    ubfx r3, r2, #24, #3            /* LoC: data/unified levels */
    cmp r3, #1
    blo .Lunsupported
    cmp r3, #2                      /* A53 has at most L1 and L2 */
    bhi .Lunsupported
    and r5, r2, #7                  /* A53 L1 needs data cache */
    cmp r5, #2
    blo .Lunsupported
    cmp r5, #4
    bhi .Lunsupported

    mov r4, #0                      /* zero-based cache level */
.Llevel:
    add r6, r4, r4, lsl #1         /* CLIDR Ctype shift = level * 3 */
    mov r5, r2, lsr r6
    and r5, r5, #7
    cmp r5, #2                      /* none / instruction-only */
    blo .Lnext_level
    cmp r5, #4                      /* data, separate, unified */
    bhi .Lunsupported

    mov r6, r4, lsl #1             /* CSSELR InD=0 */
    mcr p15, 2, r6, c0, c0, 0
    isb sy
    mrc p15, 1, r7, c0, c0, 0       /* legacy CCSIDR */
    and r5, r7, #7                  /* log2(line bytes) - 4 */
    cmp r5, #2                      /* A53: 64-byte lines */
    bne .Lunsupported
    ubfx r8, r7, #3, #10            /* ways - 1 */
    cmp r8, #15
    bhi .Lunsupported
    ubfx r9, r7, #13, #15           /* sets - 1 */
    movw r5, #4095
    cmp r9, r5
    bhi .Lunsupported
    cmp r4, #0
    bne .Lcapacity
    cmp r8, #3                      /* A53 L1D is four-way */
    bne .Lunsupported
    cmp r9, #31                     /* 8 KiB minimum */
    blo .Lunsupported
    cmp r9, #255                    /* 64 KiB maximum */
    bhi .Lunsupported
.Lcapacity:
    add r5, r8, #1
    add r6, r9, #1
    mul r5, r6, r5                 /* lines across sets and ways */
    movw r6, #0x8000               /* <= 2 MiB / 64 bytes */
    cmp r5, r6
    bhi .Lunsupported

    /* The way field starts at CLZ(ways - 1). For one way there is no way
     * field; do not shift by 32 or evaluate CLZ(0).
     */
    cmp r8, #0
    moveq r10, #0
    clzne r10, r8
    mov r12, #0                     /* way */
.Lway:
    mov r11, #0                     /* set */
.Lset:
    mov lr, r4, lsl #1             /* DC CISW level */
    orr lr, lr, r11, lsl #6        /* 64-byte set stride */
    cmp r8, #0
    orrne lr, lr, r12, lsl r10
    cmp r0, #0
    mcreq p15, 0, lr, c7, c14, 2   /* DC CISW */
    mcrne p15, 0, lr, c7, c10, 2   /* DC CSW */
    add r11, r11, #1
    cmp r11, r9
    bls .Lset
    add r12, r12, #1
    cmp r12, r8
    bls .Lway

.Lnext_level:
    add r4, r4, #1
    cmp r4, r3
    blo .Llevel
    mov r0, #0
    b .Lfinish

.Lunsupported:
    mvn r0, #0
.Lfinish:
    dsb sy
    ldr r6, [sp], #4               /* original CSSELR */
    mcr p15, 2, r6, c0, c0, 0
    isb sy
    ldr r12, [sp], #4              /* original CPSR */
    ldmia sp!, {r1-r11}
    ldr lr, [sp, #4]               /* saved original LR */
    msr cpsr_fsxc, r12             /* flags and original IRQ/FIQ masks */
    ldr r12, [sp], #8              /* saved r12; skip saved LR */
    bx lr
.size ahv_a53_clean_invalidate_all_enabled, .-ahv_a53_clean_invalidate_all_enabled
