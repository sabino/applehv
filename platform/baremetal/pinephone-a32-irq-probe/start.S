/* SPDX-License-Identifier: MIT
 * ARM64 Image wrapper: enter original AArch32 SVC diagnostic from EL2.
 */
.section .text.boot, "ax"
.global _image_start
_image_start:
    b _start
    nop
    .quad 0x80000
    .quad __image_end - _image_start
    .quad 8
    .quad 0
    .quad 0
    .quad 0
    .ascii "ARM\x64"
    .long 0

_start:
    msr daifset, #0xf
    mrs x1, CurrentEL
    cmp x1, #8
    b.ne park
    mov x1, #3                 /* EL1 physical counter and timer access */
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr
    msr hcr_el2, xzr           /* AArch32 lower EL, stage 2 disabled */
    mov x1, #0x1d3            /* AArch32 SVC, A/I/F masked, ARM state */
    msr spsr_el2, x1
    ldr x1, =0x40200000       /* Address linked into the Image below */
    msr elr_el2, x1
    isb
    eret

park:
    wfe
    b park

