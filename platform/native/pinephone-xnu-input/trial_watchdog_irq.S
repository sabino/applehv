/* SPDX-License-Identifier: MIT
 * PPI30's clock has already been acknowledged. Keep the original signal ABI,
 * reload only our 16-second system watchdog and never extend a short reset. */
.syntax unified
.arm
.section .text.ahv_trial_wdog_irq,"ax",%progbits
.global ahv_trial_wdog_irq
.type ahv_trial_wdog_irq,%function
ahv_trial_wdog_irq:
    push {r0-r5,r12,lr}
#ifdef AHV_UNATTENDED_SECONDS
    bl ahv_trial_deadline_allow
    cmp r0, #0
    beq 1f
#endif
    ldr r0, =ahv_trial_reboot_status
    ldr r0, [r0]
    cmp r0, #2
    beq 1f
    ldr r0, =ahv_trial_wdog_page
    ldr r0, [r0]
    cmp r0, #0
    beq 1f
    ldr r1, [r0,#0xb4]
    and r1, r1, #3
    cmp r1, #1
    bne 1f
    ldr r1, [r0,#0xb8]
    and r1, r1, #0xf1
    cmp r1, #0xb1
    bne 1f
    movw r1, #0x14af
    str r1, [r0,#0xb0]
    dsb sy
    ldr r0, =ahv_trial_wdog_pets
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
1:  pop {r0-r5,r12,lr}
    ldr pc, =ahv_trial_original_signal
