/* SPDX-License-Identifier: MIT
 * PPI30 tail call. The original clock handler has already
 * acknowledged the interrupt. This hook does one Device write, then calls
 * the unmodified CPU-signal dispatcher with its original register values.
 * The private bundle linker supplies the three module symbol addresses.
 * Legacy builds keep the original 4A102 code. A bounded build supplies a
 * no-argument guard and the hash-checked original CPU-signal target.
 */
#ifndef AHV_WDOG_SIGNAL_TARGET
#define AHV_WDOG_SIGNAL_TARGET 0xc06d82b8
#endif
.syntax unified
.arm
.section .text, "ax", %progbits
.global ahv_wdog_irq_pet_and_signal
.type ahv_wdog_irq_pet_and_signal, %function
ahv_wdog_irq_pet_and_signal:
#ifdef AHV_WDOG_GUARD_TARGET
    push {r0-r5, r12, lr} /* preserve caller state, keep the C stack aligned */
    ldr r12, =AHV_WDOG_GUARD_TARGET
    blx r12
    cmp r0, #1
    bne 1f
#else
    push {r0-r4, lr}
#endif
    ldr r0, =AHV_REBOOT_STATUS_VA
    ldr r0, [r0]
    cmp r0, #2
    beq 1f
    ldr r0, =AHV_WDOG_PAGE_WORD_VA
    ldr r0, [r0]
    cmp r0, #0
    beq 1f
    ldr r1, [r0, #0xb8]
    cmp r1, #0xb1        /* never reload a requested short reset */
    bne 1f
    movw r1, #0x14af
    str r1, [r0, #0xb0]
    dsb sy
    ldr r0, =AHV_WDOG_PETS_WORD_VA
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
1:
#ifdef AHV_WDOG_GUARD_TARGET
    pop {r0-r5, r12, lr}
#else
    pop {r0-r4, lr}
#endif
    ldr pc, =AHV_WDOG_SIGNAL_TARGET
