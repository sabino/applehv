/* SPDX-License-Identifier: MIT
 *
 * Minimal, one-way AArch64 EL1 to AArch32 SVC diagnostic handoff.
 * The producer cleans all payload, descriptor, and display RAM before HVC.
 * No EL2 stack or platform firmware service is used on the exception path.
 */

    .section .text.ahv_el2_hvc, "ax"
    .align 4
    /* Secure firmware setup for one CPU's nonsecure architectural timers.
     * Preserve other groups. GICv2 NS IGROUPR writes are RAZ/WI; secure PMR
     * bit7 permits subsequent NS PMR access. No interrupt is enabled here.
     */
    .global ahv_el3_ns_timer_prepare
    .type ahv_el3_ns_timer_prepare, %function
ahv_el3_ns_timer_prepare:
    mrs x0, CurrentEL
    cmp x0, #12
    b.ne ahv_el2_hvc_unexpected
    movz x0, #0x1080
    movk x0, #0x01c8, lsl #16
    ldr w1, [x0]
    movz w2, #0x4800, lsl #16
    orr w1, w1, w2
    str w1, [x0]
    movz x0, #0x2004
    movk x0, #0x01c8, lsl #16
    ldr w1, [x0]
    orr w1, w1, #0x80
    str w1, [x0]
    dsb sy
    isb
    ret
    .size ahv_el3_ns_timer_prepare, . - ahv_el3_ns_timer_prepare

    .global ahv_el2_hvc_install
    .type ahv_el2_hvc_install, %function
ahv_el2_hvc_install:
    mrs  x1, hcr_el2
    bic  x1, x1, #(1 << 29)      /* HCD=0: permit HVC from NS EL1 */
    msr  hcr_el2, x1
    adrp x0, ahv_el2_hvc_vectors
    add  x0, x0, :lo12:ahv_el2_hvc_vectors
    msr  vbar_el2, x0
    isb
    ret
    .size ahv_el2_hvc_install, . - ahv_el2_hvc_install

    .global ahv_el1_handoff_to_a32
    .type ahv_el1_handoff_to_a32, %function
ahv_el1_handoff_to_a32:
    msr daifset, #0xf
    dsb sy
    isb
    hvc #0x4846
1:  wfe
    b 1b
    .size ahv_el1_handoff_to_a32, . - ahv_el1_handoff_to_a32

    .balign 2048
    .global ahv_el2_hvc_vectors
ahv_el2_hvc_vectors:
    /* Current EL with SP0/SPx, then lower EL AArch64.  The HVC arrives
     * through the lower-EL AArch64 synchronous slot at table +0x400.
     */
    .rept 8
    b ahv_el2_hvc_unexpected
    .balign 128
    .endr
    b ahv_el2_hvc_lower_sync
    .balign 128
    .rept 7
    b ahv_el2_hvc_unexpected
    .balign 128
    .endr

ahv_el2_hvc_lower_sync:
    /* HVC from nonsecure EL1h, immediate 0x4846, fixed descriptor PA. */
    mrs x1, esr_el2
    lsr x2, x1, #26
    cmp x2, #0x16
    b.ne ahv_el2_hvc_unexpected
    and x2, x1, #0xffff
    mov x3, #0x4846
    cmp x2, x3
    b.ne ahv_el2_hvc_unexpected
    mrs x1, spsr_el2
    and x2, x1, #0xf
    cmp x2, #5
    b.ne ahv_el2_hvc_unexpected
    movz x2, #0x4320, lsl #16
    cmp x0, x2
    b.ne ahv_el2_hvc_unexpected

    /* Validate the immutable descriptor contract before crossing state.
     * The separately reserved 4 MiB scanout window is outside the 48 MiB
     * initializer heap and the existing XNU arena at 0x50000000.
     */
    ldr w3, [x0, #0]
    movz w4, #0x4841
    movk w4, #0x4246, lsl #16
    cmp w3, w4                    /* 'AHFB' */
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #4]
    cmp w3, #1                    /* version */
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #8]
    cmp w3, #64                   /* descriptor size */
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #12]
    cmp w3, #3                    /* MMU and D-cache off */
    b.ne ahv_el2_hvc_unexpected

    ldr w3, [x0, #16]            /* fixed reserved framebuffer PA */
    movz w4, #0x47c0, lsl #16
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #20]
    movz w4, #0x4800
    movk w4, #0x003f, lsl #16    /* exactly 720 * 1440 * 4 bytes */
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #24]
    cmp w3, #720
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #28]
    mov w4, #1440
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #32]
    mov w4, #2880
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #36]
    cmp w3, #1
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #40]
    movz w4, #0x2000
    movk w4, #1, lsl #16         /* 0x12000 */
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #44]
    cmp w3, #0x1000
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #48]
    movz w4, #0x4300, lsl #16
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #52]
    cmp w3, #0x10000
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #56]
    movz w4, #0x430f, lsl #16
    cmp w3, w4
    b.ne ahv_el2_hvc_unexpected
    ldr w3, [x0, #60]
    cmp w3, #0x10000
    b.ne ahv_el2_hvc_unexpected

    /* EL1 data has been cleaned.  Remove its translation/cache state
     * before selecting AArch32 for the exception return.
     */
    /* Retire both inherited timer sources before the next EL1 unmasks IRQ.
     * Nonsecure PPI27/30 have been assigned by reviewed secure firmware.
     */
    mov x1, #2
    msr cntv_ctl_el0, x1
    msr cntp_ctl_el0, x1
    movz x2, #0x1180
    movk x2, #0x01c8, lsl #16
    movz w1, #0x4800, lsl #16
    str w1, [x2]
    dsb sy
    mrs x1, sctlr_el1
    movz x2, #0x3007
    movk x2, #0x7208, lsl #16    /* M,A,C,I,V,WXN,EE,TRE,AFE,TE */
    bic x1, x1, x2               /* preserve implementation RES1 bits */
    msr sctlr_el1, x1
    isb
    mrs x1, hcr_el2
    bic x1, x1, #(1 << 31)       /* RW=0: EL1 executes AArch32 */
    msr hcr_el2, x1
    isb
    movz x1, #0x1d3             /* AArch32 SVC, A/I/F masked */
    msr spsr_el2, x1
    movz x1, #0x4300, lsl #16   /* ARM-state entry; bit 0 clear */
    msr elr_el2, x1
    dsb sy
    isb
    eret

ahv_el2_hvc_unexpected:
2:  wfe
    b 2b
