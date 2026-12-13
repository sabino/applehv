/* SPDX-License-Identifier: MIT */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_display_entry
a32_display_entry:
    cpsid aif
    cps #0x12
    ldr sp, =0x430ff000
    cps #0x13
    ldr sp, =0x43100000
    ldr r1, =__bss_start
    ldr r2, =__bss_end
    mov r3, #0
1:  cmp r1, r2
    strlo r3, [r1], #4
    blo 1b
    ldr r1, =vectors
    mcr p15, 0, r1, c12, c0, 0
    isb
    bl a32_timer_main
park:
    cpsid aif
    wfe
    b park
.balign 32
vectors:
    b park
    b park
    b park
    b park
    b park
    b park
    b timer_irq
    b park
timer_irq:
    push {r0-r12, lr}
    bl a32_timer_irq
    pop {r0-r12, lr}
    subs pc, lr, #4
