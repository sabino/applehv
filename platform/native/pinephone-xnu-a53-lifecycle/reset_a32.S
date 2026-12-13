/* SPDX-License-Identifier: MIT
 * Explicit post-storage-drain A64 board reset backend. No firmware address.
 * EL2 owns PSCI SYSTEM_RESET and normally never returns from this service.
 */
.syntax unified
.arm
.text
.balign 4
.global ahv_a53_hvc_system_reset
.type ahv_a53_hvc_system_reset,%function
ahv_a53_hvc_system_reset:
    push {r0, lr}             /* Preserve the mapped fallback VA across HVC. */
    cmp r0, #0
    beq .Lrequest_hvc
    bl ahv_a64_reset_watchdog_arm /* Only entered after successful storage drain. */
    cmp r0, #0
    bne .Lreset_park
.Lrequest_hvc:
    dsb sy
    movw r0, #0x5652
    movt r0, #0x4148          /* Existing resident EL2 AHVR protocol. */
    hvc #0x5253
    pop {r1, lr}
.Lreset_park:
    cpsid if
1:  wfi
    b 1b
.size ahv_a53_hvc_system_reset,.-ahv_a53_hvc_system_reset
