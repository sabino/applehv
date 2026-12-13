/* SPDX-License-Identifier: MIT
 * ARM-state callbacks. The observed XNU ABI supplies per-CPU data in r3.
 * The FIQ vector branches through the installed handler pointer with banked
 * r8 = per-CPU data and r10 = mapped GICC base.
 */
.syntax unified
.arm
.text

.global a53_xnu_get_timebase
.type a53_xnu_get_timebase, %function
a53_xnu_get_timebase:
    isb
    mrrc p15, 0, r0, r1, c14
    ldr r2, [r3, #0x54]
    adds r0, r0, r2
    ldr r2, [r3, #0x58]
    adc r1, r1, r2
    bx lr

.global a53_xnu_get_decrementer
.type a53_xnu_get_decrementer, %function
a53_xnu_get_decrementer:
    mrc p15, 0, r0, c14, c2, 0
    bx lr

.global a53_xnu_set_decrementer
.type a53_xnu_set_decrementer, %function
a53_xnu_set_decrementer:
    str r0, [r3, #0x64]
    mcr p15, 0, r0, c14, c2, 0
    mov r1, #1
    mcr p15, 0, r1, c14, c2, 1
    isb
    bx lr

.global a53_xnu_fiq_handler
.type a53_xnu_fiq_handler, %function
a53_xnu_fiq_handler:
    ldr r11, [r10, #0xc]     /* GICC_IAR; only PPI 30 is enabled. */
    cmp r11, #30
    bne 2f                    /* FIQ remains timer-only. */
    mov r9, r11
    mov r11, #0
    mcr p15, 0, r11, c14, c2, 1 /* Mask timer level before EOI. */
    str r9, [r10, #0x10]     /* GICC_EOIR. */
    mrs r11, spsr
    tst r11, #0x80           /* XNU defers the clock if IRQ was masked. */
    beq 1f
    ldr r11, [r8, #0x7c]    /* Mapped GICD saved by ml_init_timebase. */
    movw r9, #0x0001
    movt r9, #0x0001        /* SGI 1, target CPU 0. */
    str r9, [r11, #0xf00]   /* GICD_SGIR. */
1:
    mvn r11, #0
    str r11, [r8, #0x64]    /* XNU's decrementer shadow sentinel. */
    ldr r9, [r8, #0x70]     /* Restore banked FIQ vector target. */
    ldr r11, [r8, #0x7c]    /* Restore banked GICD base. */
    b xnu_decrementer_entry
2:
    b 2b

.global a53_xnu_irq_handler
.type a53_xnu_irq_handler, %function
a53_xnu_irq_handler:
    push {r4, r5, r6, lr}
    mov r5, r0
    ldr r4, [r5, #0xc]      /* GICC_IAR, including the SGI source bits. */
    ubfx r6, r4, #0, #10
    cmp r6, #1
    bne 3f
    bl xnu_cpu_signal_handler
    str r4, [r5, #0x10]     /* GICC_EOIR with the full IAR value. */
    pop {r4, r5, r6, pc}
3:
    movw r0, #1023
    cmp r6, r0             /* Spurious ID has no matching EOI. */
    beq 4f
    cmp r6, #1020           /* Other special IDs also have no EOI. */
    bhs 4f
    ldr r0, =a53_xnu_unexpected_irq_id
    ldr r2, [r0]
    mvn r3, #0
    cmp r2, r3
    streq r6, [r0]          /* First ID, reported later in thread context. */
    cmp r6, #16             /* SGIs cannot be masked with ICENABLER. */
    blo 5f
    mov r0, r6, lsr #5
    add r0, r1, r0, lsl #2  /* r1 is mapped GICD from cpu_data+0xb4. */
    and r2, r6, #31
    mov r3, #1
    lsl r3, r3, r2
    str r3, [r0, #0x180]    /* Mask this PPI or SPI before EOI. */
    dsb sy
5:  str r4, [r5, #0x10]
4:
    pop {r4, r5, r6, pc}

.data
.balign 4
.global a53_xnu_unexpected_irq_id
a53_xnu_unexpected_irq_id: .word 0xffffffff
