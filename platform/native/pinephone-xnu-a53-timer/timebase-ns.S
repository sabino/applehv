/* SPDX-License-Identifier: MIT
 * Combined nonsecure XNU IRQ callback. _fleh_irq owns the saved-state return.
 * One IAR read routes PPI30 to the clock path and SGI1 to XNU's existing CPU
 * signal dispatcher. Every handled EOI writes the full, unmasked IAR word.
 * All C callees preserve fixed r9.
 */
.syntax unified
.arm
.text
.global a53_xnu_ns_irq_handler
.type a53_xnu_ns_irq_handler, %function
a53_xnu_ns_irq_handler:
    push {r4-r8, lr}
    mov r5, r0
    ldr r7, =a53_xnu_ns_state
    ldr r4, [r5, #0xc]
    str r4, [r7, #20]
    ubfx r6, r4, #0, #10
    cmp r6, #30
    beq timer
    cmp r6, #1
    beq sgi
    b unexpected
timer:
    mov r0, #2
    mcr p15, 0, r0, c14, c2, 1
    isb
    str r4, [r5, #0x10]   /* full IAR, retired level before clock dispatch */
    dsb sy
    ldr r8, [r7]
    mvn r0, #0
    str r0, [r8, #0x64]   /* expired decrementer shadow */
    ldr r0, [r8, #0x30]
    orr r0, r0, #1        /* bit0: original pending-clock signal */
    str r0, [r8, #0x30]
    dmb sy
    ldr r0, [r7, #12]
    add r0, r0, #1
    str r0, [r7, #12]
    bl xnu_cpu_signal_handler
    ldr r0, [r7, #16]
    add r0, r0, #1
    str r0, [r7, #16]
    pop {r4-r8, pc}
sgi:
    /* Match the legacy SGI1 order: dispatch, then retire the full IAR. */
    bl xnu_cpu_signal_handler
    str r4, [r5, #0x10]
    dsb sy
    pop {r4-r8, pc}
unexpected:
    movw r0, #1023
    cmp r6, r0
    popeq {r4-r8, pc}
    str r4, [r7, #24]
1:  wfe
    b 1b
.global a53_xnu_ns_unexpected_fiq
.type a53_xnu_ns_unexpected_fiq, %function
a53_xnu_ns_unexpected_fiq:
2:  wfe
    b 2b
