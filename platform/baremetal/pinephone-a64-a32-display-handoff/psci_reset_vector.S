/* SPDX-License-Identifier: MIT
 * Resident EL2 handler for one AArch32 guest reset request. This replaces
 * only the lower-AArch32 synchronous vector's branch in the pinned NuttX
 * initializer. All other EL2 exception vectors retain their old behavior.
 */
.section .text, "ax", %progbits
.global ahv_el2_a32_reset
.type ahv_el2_a32_reset, %function
ahv_el2_a32_reset:
    mrs x1, esr_el2
    and w1, w1, #0xfe00ffff  /* EC, IL and immediate; ignore reserved ISS. */
    movz w2, #0x5253
    movk w2, #0x4a00, lsl #16 /* A32 HVC, IL=1, private immediate. */
    cmp w1, w2
    b.ne ahv_el2_reset_unexpected
    mrs x1, spsr_el2
    and w1, w1, #0x1f
    cmp w1, #0x13         /* Only the AArch32 EL1 SVC reset path. */
    b.ne ahv_el2_reset_unexpected
    movz w2, #0x5652
    movk w2, #0x4148, lsl #16
    cmp w0, w2            /* AHVR request word */
    b.ne ahv_el2_reset_unexpected

    movz w0, #9
    movk w0, #0x8400, lsl #16 /* PSCI SYSTEM_RESET, SMC32 */
    smc #0

    /* TF-A should not return. If it does, start the A64 whole-system
     * watchdog using its mandatory restart key before parking. */
    movz x1, #0x0c00
    movk x1, #0x01c2, lsl #16
    mov w2, #1
    str w2, [x1, #0xb4]
    str w2, [x1, #0xb8]
    movz w2, #0x14af
    str w2, [x1, #0xb0]
    dsb sy
ahv_el2_reset_unexpected:
1:  wfe
    b 1b
.size ahv_el2_a32_reset, . - ahv_el2_a32_reset
