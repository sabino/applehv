/* SPDX-License-Identifier: MIT
 * Terminal AArch32 IRQ/FIQ test. No guest return to EL2 is attempted.
 */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40310000
    ldr r1, =vectors
    mcr p15, 0, r1, c12, c0, 0
    isb
    cps #0x12                 /* Give IRQ mode its own stack. */
    ldr sp, =0x40320000
#ifdef APPLEHV_FIQ_PROBE
    cps #0x11                 /* FIQ has separate banked SP and LR. */
    ldr sp, =0x40330000
#endif
    cps #0x13
    bl probe_main
park:
    wfe
    b park

.balign 32
vectors:
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b fault_entry
    b irq_entry
#ifdef APPLEHV_FIQ_PROBE
    b fiq_entry
#else
    b fault_entry
#endif

irq_entry:
#ifdef APPLEHV_FIQ_PROBE
    b fault_entry
#else
    bl irq_main
    b park
#endif

#ifdef APPLEHV_FIQ_PROBE
fiq_entry:
    bl fiq_main
    b park
#endif

fault_entry:
    bl fault_main
    b park
