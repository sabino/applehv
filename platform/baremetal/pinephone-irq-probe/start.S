/* SPDX-License-Identifier: MIT */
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
    mov x20, x0                   /* FDT pointer from booti/direct kernel */
    adr x1, el2_stack_top
    mov sp, x1
    adr x1, el1_stack_top
    msr sp_el1, x1
    adr x1, el1_vectors
    msr vbar_el1, x1
    mov x1, #3                    /* EL1 physical timer/counter access */
    msr cnthctl_el2, x1
    msr cntvoff_el2, xzr
    mov x1, #0x80000000           /* AArch64 at EL1 */
    msr hcr_el2, x1
    adr x1, el1_main
    msr elr_el2, x1
    mov x1, #0x3c5               /* masked DAIF, EL1h */
    msr spsr_el2, x1
    mov x0, x20
    isb
    eret

el1_main:
    bl probe_main
park:
    wfe
    b park

.macro VECTOR target
    b \target
    .space 124
.endm

.balign 2048
el1_vectors:
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR irq_entry             /* current EL, SP_EL1, IRQ: +0x280 */
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry
    VECTOR fault_entry

irq_entry:
    bl irq_main
    b park

fault_entry:
    mrs x0, esr_el1
    mrs x1, far_el1
    bl fault_main
    b park

.section .data, "aw"
.balign 16
    .space 4096
el2_stack_top:
    .space 4096
el1_stack_top:
