/* SPDX-License-Identifier: MIT
 * QEMU-only secure reset entry for the original PinePhone AArch32 bootstrap.
 * The separately loaded A32 bootstrap starts at 0x40200000 and supplies its
 * own stack and kernel boot arguments. No kernel or firmware bytes live here.
 */
.section .text.boot, "ax"
.global _secure_entry
.type _secure_entry, %function
_secure_entry:
    msr daifset, #0xf
    mrs x0, CurrentEL
    cmp x0, #12                     /* Reset must enter secure EL3. */
    b.ne .Lpark

    /* Shared original helper configures PPI27/PPI30 as Group 1. It does not
     * enable either interrupt; the nonsecure kernel owns that decision.
     */
    bl ahv_el3_ns_timer_prepare
    mov x0, #0xdb1                  /* NS, RES1, SMD, HCE, RW, ST. */
    msr scr_el3, x0
    msr cptr_el3, xzr
    adr x0, .Lnonsecure_el2
    msr elr_el3, x0
    mov x0, #0x3c9                  /* Nonsecure EL2h, DAIF masked. */
    msr spsr_el3, x0
    isb
    eret

.Lnonsecure_el2:
    mov x0, #3                      /* EL1 physical counter/timer access. */
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    msr cnthp_ctl_el2, xzr
    msr cptr_el2, xzr               /* No EL2 FP/SIMD traps. */
    /* Match the reviewed physical handoff: retire inherited timer sources
     * and disable only the two Group 1 timer PPIs before the A32 kernel.
     */
    mov x0, #2
    msr cntv_ctl_el0, x0
    msr cntp_ctl_el0, x0
    movz x1, #0x1180
    movk x1, #0x01c8, lsl #16       /* A64 GICD_ICENABLER0. */
    movz w0, #0x4800, lsl #16       /* PPI27 | PPI30. */
    str w0, [x1]
    dsb sy
    msr hcr_el2, xzr                /* Lower EL is AArch32, stage 2 off. */
    mov x0, #0x0800
    movk x0, #0x30d0, lsl #16       /* EL1 SCTLR RES1; M/C/I disabled. */
    msr sctlr_el1, x0
    mov x0, #0x1d3                  /* AArch32 SVC, ARM, A/I/F masked. */
    msr spsr_el2, x0
    ldr x0, =0x40200000            /* Separately loaded original A32 stub. */
    msr elr_el2, x0
    isb
    eret

.Lpark:
    wfe
    b .Lpark
.size _secure_entry, . - _secure_entry
