/* SPDX-License-Identifier: MIT
 * AArch32 EL1 Cortex-A53 D-cache clean by VA to PoC.
 * ABI: r0=VA, r1=byte length; r0=first VA beyond the last cleaned line.
 * r2/r3 and APSR are caller-clobbered, r4-r12/LR/SP are preserved.
 * No stack or other ordinary memory access in the maintenance routine.
 */
.syntax unified
.arm
.text
.balign 4
.global ahv_a53_clean_dcache_va_range
.type ahv_a53_clean_dcache_va_range,%function
ahv_a53_clean_dcache_va_range:
    mrc p15,0,r2,c0,c0,0       /* MIDR: require Arm Cortex-A53. */
    mov r3,r2,lsr #24
    cmp r3,#0x41
    bne .Lunsupported
    ubfx r3,r2,#4,#12
    movw r2,#0x0d03
    cmp r3,r2
    bne .Lunsupported
    mrc p15,0,r2,c0,c0,1       /* CTR.DminLine, log2(words). */
    ubfx r3,r2,#16,#4
    cmp r3,#4                   /* A53 minimum 16 words = 64 bytes. */
    bne .Lunsupported
    cmp r1,#0
    beq .Lempty
    adds r1,r0,r1               /* exclusive end; reject 32-bit wrap. */
    bcs .Lunsupported
    bic r0,r0,#63               /* first containing 64-byte line. */
    dsb sy                      /* make preceding PTE store visible. */
.Lline:
    cmp r0,r1
    bhs .Ldone
    mcr p15,0,r0,c7,c10,1      /* DCCMVAC: clean VA line to PoC. */
    adds r0,r0,#64
    bcs .Ldone                 /* final line at top of VA space. */
    b .Lline
.Lempty:
    bic r0,r0,#63
.Ldone:
    dsb sy                      /* complete maintenance before caller. */
    bx lr
.Lunsupported:
    cpsid if                    /* fail closed; caller cannot test status. */
    dsb sy
1:  wfe
    b 1b
.size ahv_a53_clean_dcache_va_range,.-ahv_a53_clean_dcache_va_range
