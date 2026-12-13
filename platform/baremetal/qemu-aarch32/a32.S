/* SPDX-License-Identifier: MIT
 * Original AArch32 supervisor tests, not Apple code or a kernel patch.
 * MMU/cache initially off, interrupts masked, little endian, HCR_EL2=0.
 * Known deliberate faults alone may resume. Everything else fails closed.
 */
#include "contract.h"
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x40310000
    ldr r8, =REPORT_BASE
    ldr r1, =REPORT_MAGIC
    str r1, [r8, #R_MAGIC]
    mrs r1, cpsr
    str r1, [r8, #R_SVC]
    mrc p15, 0, r1, c0, c0, 0
    str r1, [r8, #R_MIDR]
    mrc p15, 0, r1, c0, c1, 4
    str r1, [r8, #R_MMFR0]
    mrc p15, 0, r1, c1, c0, 0
    str r1, [r8, #R_INITIAL_SCTLR]
    ldr r1, =a32_vectors
    mcr p15, 0, r1, c12, c0, 0
    isb
    /* These handlers use registers only, so need no exception-mode stacks. */
    cmp r0, #0
    bne unexpected_udf
    ldr r1, =thumb_test
    blx r1
known_udf:
    udf #0
    /* Observe the ARM1176 PPMR tuple on the A53 model; never emulate its value. */
    ldr r0, =0xdeadbeef
ppmr_read:
    mrc p15, 0, r0, c15, c2, 4
    str r0, [r8, #R_PPMR_VALUE]
    ldr r1, [r8, #R_PPMR_RESULT]
    cmp r1, #0
    moveq r1, #2                   /* read completed */
    str r1, [r8, #R_PPMR_RESULT]

    /* Original short-descriptor table: identity RAM plus one high alias.
     * Domain 0 client; AP=privileged RW; TEX=001, C=B=0 (normal uncached).
     * TTBCR.N=2 selects TTBR1 for the high alias; both use this table.
     */
    ldr r0, =TABLE_BASE
    mov r1, #0
    mov r2, #4096
zero_table:
    str r1, [r0], #4
    subs r2, r2, #1
    bne zero_table
    ldr r0, =TABLE_BASE
    ldr r1, =0x40001402
    mov r2, #0x400
identity_sections:
    str r1, [r0, r2, lsl #2]
    add r1, r1, #0x100000
    add r2, r2, #1
    cmp r2, #0x410
    blo identity_sections
    ldr r1, =0x40501402
    ldr r2, =0xc05
    str r1, [r0, r2, lsl #2]
    /* Native-style MMIO mapping: no use of the ARM1176 PPMR. */
    ldr r1, =UART_DESCRIPTOR
    ldr r2, =(UART_ALIAS >> 20)
    str r1, [r0, r2, lsl #2]
    ldr r1, [r0, r2, lsl #2]
    str r1, [r8, #R_UART_DESCRIPTOR]
    ldr r1, =DATA_BASE
    ldr r2, =DATA_PATTERN
    str r2, [r1]
    dsb sy
    mcr p15, 0, r0, c2, c0, 0
    mcr p15, 0, r0, c2, c0, 1
    mov r1, #2
    mcr p15, 0, r1, c2, c0, 2
    mov r1, #1
    mcr p15, 0, r1, c3, c0, 0
    mov r1, #0
    mcr p15, 0, r1, c8, c7, 0
    dsb sy
    isb
    mrc p15, 0, r0, c1, c0, 0
    orr r0, r0, #1
    mcr p15, 0, r0, c1, c0, 0
    isb
    mrc p15, 0, r0, c1, c0, 0
    str r0, [r8, #R_MMU_SCTLR]
    ldr r0, =DATA_ALIAS
    ldr r1, [r0]
    str r1, [r8, #R_ALIAS_VALUE]
    ldr r0, =BAD_ADDRESS
known_abort:
    ldr r1, [r0]
    /* Print from the actual A32 payload through its translated Device mapping. */
    ldr r0, =hello_message
    bl print_mapped_uart
    mov r0, #1
    str r0, [r8, #R_UART_DONE]
    mrs r1, cpsr
    str r1, [r8, #R_FINAL_SVC]
    dsb sy
    mrc p15, 0, r1, c1, c0, 0
    bic r1, r1, #1
    mcr p15, 0, r1, c1, c0, 0
    isb
    mov r1, #1
    str r1, [r8, #R_DONE]
    ldr r1, =exit_next
    str r1, [r8, #R_EXIT_PC]
    dsb sy
    hvc #0x53
exit_next:
    b unexpected

unexpected_udf:
    udf #1                        /* negative control: must NOT resume */
    b unexpected

print_mapped_uart:
    ldr r1, =UART_ALIAS
next_char:
    ldrb r2, [r0], #1
    cmp r2, #0
    bxeq lr
wait_uart:
    ldr r3, [r1, #0x18]
    tst r3, #0x20
    bne wait_uart
    str r2, [r1]
    b next_char

.balign 32
a32_vectors:
    b unexpected
    b undef_handler
    b svc_handler
    b unexpected
    b abort_handler
    b unexpected
    b unexpected
    b unexpected

svc_handler:
    ldr r2, =thumb_after_svc
    cmp lr, r2
    bne unexpected
    /* MRS CPSR does not expose the running T bit. Exception SPSR does. */
    mrs r2, spsr
    str r2, [r8, #R_THUMB]
    movs pc, lr

undef_handler:
    sub r2, lr, #4
    ldr r3, =known_udf
    cmp r2, r3
    beq expected_udf
    ldr r3, =ppmr_read
    cmp r2, r3
    bne unexpected
    mov r2, #1                    /* unsupported tuple -> Undefined */
    str r2, [r8, #R_PPMR_RESULT]
    movs pc, lr
expected_udf:
    mrs r2, cpsr
    str r2, [r8, #R_UND_MODE]
    mrs r2, spsr
    str r2, [r8, #R_UND_SPSR]
    ldr r2, [r8, #R_UDF_COUNT]
    add r2, r2, #1
    str r2, [r8, #R_UDF_COUNT]
    movs pc, lr

abort_handler:
    sub r2, lr, #8
    ldr r3, =known_abort
    cmp r2, r3
    bne unexpected
    mrc p15, 0, r2, c5, c0, 0
    str r2, [r8, #R_DFSR]
    mrc p15, 0, r2, c6, c0, 0
    str r2, [r8, #R_DFAR]
    mrs r2, cpsr
    str r2, [r8, #R_ABT_MODE]
    mrs r2, spsr
    str r2, [r8, #R_ABT_SPSR]
    ldr r2, [r8, #R_ABORT_COUNT]
    add r2, r2, #1
    str r2, [r8, #R_ABORT_COUNT]
    subs pc, lr, #4                /* skip only the deliberate fault */

unexpected:
    mov r2, #1
    str r2, [r8, #R_FAILURE]
    dsb sy
    hvc #0x54
1:  wfe
    b 1b
.ltorg
.thumb
.thumb_func
thumb_test:
    mov r4, lr
    svc #0x23
thumb_after_svc:
    bx r4
.section .rodata, "a"
hello_message:
    .asciz "Hello, world from AArch32! MMU on, Device-mapped UART.\n"
