/* SPDX-License-Identifier: MIT
 * Pinned 4A102 machine_restart continuation after successful MMC drain.
 * The AArch32 guest requests reset through the resident EL2 vector. EL2
 * validates this private HVC and calls TF-A's PSCI SYSTEM_RESET by SMC.
 * If EL2 unexpectedly returns, explicitly start WDOG0 and wait.
 */
.syntax unified
.thumb
.section .text, "ax", %progbits
.thumb_func
.global ahv_psci_restart
.type ahv_psci_restart, %function
ahv_psci_restart:
    dsb sy
    movw r0, #0x5652
    movt r0, #0x4148       /* private AHVR reset request */
    hvc #0x5253

    ldr r1, =0xc06d8930   /* pinned ahv_watchdog_va in timer module */
    ldr r1, [r1]
    cbz r1, 1f
    movs r2, #1
    str.w r2, [r1, #0xb4] /* whole-system reset */
    str.w r2, [r1, #0xb8] /* shortest watchdog interval */
    movw r2, #0x14af
    str.w r2, [r1, #0xb0] /* restart key, absent in old hook */
    dsb sy
1:  wfi
    b 1b
.size ahv_psci_restart, . - ahv_psci_restart
