/* SPDX-License-Identifier: MIT
 * AArch64 Image entry, before the initializer's stack/MMU setup. x0..x3 and
 * LR retain the Linux Image boot contract; only IP scratch registers change.
 * Numeric provenance: Linux v6.12 sunxi_wdt.c and the A64 timer DT binding. */
.section .text.ahv_trial_watchdog_entry,"ax",%progbits
.balign 4
.global ahv_trial_watchdog_entry
.type ahv_trial_watchdog_entry,%function
ahv_trial_watchdog_entry:
    movz x16, #0x0c00
    movk x16, #0x01c2, lsl #16
    ldr w17, [x16,#0xb4]
    and w17, w17, #0xfffffffc
    orr w17, w17, #1
    str w17, [x16,#0xb4]
    ldr w17, [x16,#0xb8]
    and w17, w17, #0xffffff0f
    orr w17, w17, #0x30
    orr w17, w17, #0x80
    orr w17, w17, #1
    str w17, [x16,#0xb8]
    mov w17, #0x14af
    str w17, [x16,#0xb0]
    dsb sy
#ifdef AHV_TRIAL_WDOG_STALL_PROBE
1:  wfe
    b 1b
#else
    b ahv_trial_initializer_resume
#endif
