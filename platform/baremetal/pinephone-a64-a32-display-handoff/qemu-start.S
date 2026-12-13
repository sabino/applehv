/* SPDX-License-Identifier: MIT
 * Original CPU-only harness. QEMU starts this Image at nonsecure EL2.
 * Unlike the physical producer, EL1 starts here without an enabled MMU.
 */
.section .text.boot, "ax"
.global _image_start
_image_start:
    b start
    nop
    .quad 0x80000
    .quad __image_end - _image_start
    .quad 8
    .quad 0
    .quad 0
    .quad 0
    .ascii "ARM\x64"
    .long 0
start:
    msr daifset, #0xf
    mrs x1, CurrentEL
    cmp x1, #8
    b.ne park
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
#ifdef BAD_HVC
    hvc #0
#else
    bl ahv_el1_handoff_to_a32
#endif
park:
    wfe
    b park
