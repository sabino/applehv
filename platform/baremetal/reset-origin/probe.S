/* SPDX-License-Identifier: MIT
 * Original QEMU virt fixture. The production handler is linked unchanged.
 * This seeds exception registers; it does not claim to execute an A32 HVC.
 * The EL3 sink never returns, so no platform watchdog service is modeled.
 */
.section .text.boot, "ax", %progbits
.global _start
_start:
    msr daifset, #15
    adr x3, fixture_state
    mrs x1, CurrentEL
    str x1, [x3]
    cmp x1, #12
    b.ne fixture_failure_park
    adr x1, fixture_el3_vectors
    msr vbar_el3, x1
    mov x1, #0x531           /* NS, RES1, HCE, RW; SMC remains enabled. */
    msr scr_el3, x1
    msr cptr_el3, xzr
    adr x1, fixture_el2
    msr elr_el3, x1
    mov x1, #0x3c9           /* EL2h, DAIF masked. */
    msr spsr_el3, x1
    isb
    eret

.section .text.fixture, "ax", %progbits
.global fixture_el2
fixture_el2:
    adr x1, fixture_el2_vectors
    msr vbar_el2, x1
    msr hcr_el2, xzr
    adr x3, fixture_case
    ldp x1, x2, [x3]
    msr esr_el2, x1
    msr spsr_el2, x2
    ldr x0, [x3, #16]
    mrs x1, esr_el2
    mrs x2, spsr_el2
    adr x3, fixture_state
    stp x1, x2, [x3, #8]
    str x0, [x3, #24]
    mrs x1, CurrentEL
    str x1, [x3, #104]
    isb
    b ahv_el2_a32_reset

fixture_el3_sink:
    adr x3, fixture_state
    ldr x1, [x3, #32]
    add x1, x1, #1
    str x1, [x3, #32]
    str x0, [x3, #40]
    mrs x1, esr_el3
    str x1, [x3, #48]
    mrs x1, elr_el3
    str x1, [x3, #56]
    mrs x1, spsr_el3
    str x1, [x3, #64]
    mrs x1, CurrentEL
    str x1, [x3, #96]
.global fixture_sink_park
fixture_sink_park:
    wfe
    b fixture_sink_park

fixture_el2_failure:
    mrs x1, esr_el2
    mrs x2, elr_el2
    b fixture_failure
fixture_el3_failure:
    mrs x1, esr_el3
    mrs x2, elr_el3
fixture_failure:
    adr x3, fixture_state
    mrs x0, CurrentEL
    stp x0, x1, [x3, #72]
    str x2, [x3, #88]
.global fixture_failure_park
fixture_failure_park:
    wfe
    b fixture_failure_park

.section .vectors.el3, "ax", %progbits
.balign 2048
.global fixture_el3_vectors
fixture_el3_vectors:
.rept 8
    b fixture_el3_failure
    .balign 128
.endr
    b fixture_el3_sink        /* Lower AArch64 synchronous exception. */
    .balign 128
.rept 7
    b fixture_el3_failure
    .balign 128
.endr

.section .vectors.el2, "ax", %progbits
.balign 2048
fixture_el2_vectors:
.rept 16
    b fixture_el2_failure
    .balign 128
.endr

.section .data, "aw", %progbits
.balign 8
.global fixture_case
fixture_case:
    .zero 24                 /* ESR_EL2, SPSR_EL2, initial x0. */
.global fixture_state
fixture_state:
    .zero 112                /* Fourteen independently inspected words. */
