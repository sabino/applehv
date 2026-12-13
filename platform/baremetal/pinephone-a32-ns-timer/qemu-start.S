/* SPDX-License-Identifier: MIT
 * Enter through reset EL3 with QEMU security extensions enabled.
 */
.section .text.boot, "ax"
.global _image_start
_image_start:
    msr daifset, #0xf
    mrs x1, CurrentEL
    cmp x1, #12
    b.ne park
    bl ahv_el3_ns_timer_prepare
#ifdef OMIT_TIMER_GROUP
    /* Control differs only in PPI30 grouping; keep NS PMR access. */
    movz x0, #0x1080
    movk x0, #0x01c8, lsl #16
    ldr w1, [x0]
    bic w1, w1, #(1 << 30)
    str w1, [x0]
    dsb sy
#endif
    mov x1, #0xdb1            /* NS, RES1, SMD, HCE, RW, ST */
    msr scr_el3, x1
    msr cptr_el3, xzr
    adr x1, el2_start
    msr elr_el3, x1
    mov x1, #0x3c9
    msr spsr_el3, x1
    isb
    eret
el2_start:
    mov x1, #(1 << 31)
    msr hcr_el2, x1
    mov x1, #3
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr
    msr cnthp_ctl_el2, xzr
    mov x1, #0x0800
    movk x1, #0x30d0, lsl #16
    msr sctlr_el1, x1
    bl ahv_el2_hvc_install
    ldr x1, =0x41000000
    msr sp_el1, x1
    adr x1, el1_start
    msr elr_el2, x1
    mov x1, #0x3c5
    msr spsr_el2, x1
    isb
    eret
el1_start:
    movz x0, #0x4320, lsl #16
    bl ahv_el1_handoff_to_a32
park:
    wfe
    b park
