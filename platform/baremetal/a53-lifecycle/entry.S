/* SPDX-License-Identifier: MIT; synthetic EL2 instrumentation, never production. */
#include "layout.h"
.section .text.boot,"ax"
.global _start
_start:
    msr daifset, #15
    mov x0, #0x407e0000
    mov sp, x0
    msr hcr_el2, xzr
    mov x0, #0x33ff
    msr cptr_el2, x0
    msr hstr_el2, xzr
    ldr x0, =el2_vectors
    msr vbar_el2, x0
    mov x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    movz x0, #0x0838
    movk x0, #0x00c5, lsl #16
    msr sctlr_el1, x0
    mov x0, #PROBE_SAMPLE
    bl ahv_a53_capture_el2_receipt
    cbnz w0, fail
    mov x0, #0x1d3
    msr spsr_el2, x0
    mov x0, #0x40200000
    msr elr_el2, x0
    isb
    eret
.balign 2048
el2_vectors:
.rept 12
    b fail
    .balign 128
.endr
    b lower_a32_sync
    .balign 128
.rept 3
    b fail
    .balign 128
.endr

lower_a32_sync:
    sub sp, sp, #256
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    stp x20, x21, [sp, #160]
    stp x22, x23, [sp, #176]
    stp x24, x25, [sp, #192]
    stp x26, x27, [sp, #208]
    stp x28, x29, [sp, #224]
    str x30, [sp, #240]
    mrs x0, spsr_el2
    and x1, x0, #0x3ff
    cmp x1, #0x1d3
    b.ne fail
    mrs x0, esr_el2
    lsr x1, x0, #26
    ldr x5, =PROBE_MAIL
    cmp x1, #0x12
    b.eq hvc_request
    cmp x1, #3
    b.eq cache_operation
    cmp x1, #1
    b.eq wait_operation
    b fail
hvc_request:
    and x0, x0, #0xffff
    mov x1, #0x6101
    cmp x0, x1
    b.eq cache_begin
    mov x1, #0x6102
    cmp x0, x1
    b.eq all_traps_off
    mov x1, #0x6103
    cmp x0, x1
    b.eq wfi_begin
    mov x1, #0x6104
    cmp x0, x1
    b.eq guard_begin
    mov x1, #0x6105
    cmp x0, x1
    b.eq reset_begin
    mov x1, #0x5253
    cmp x0, x1
    b.ne fail
    ldr w0, [x5]
    cmp w0, #4
    b.ne fail
    ldr w0, [sp]
    movz w1, #0x5652
    movk w1, #0x4148, lsl #16
    cmp w0, w1
    b.ne fail
    /* Ordinary fixture RAM must already be armed on HVC entry, before
     * this test monitor returns. A zero argument explicitly omits the net. */
    ldr w1, [x5, #48]
    cbz w1, reset_sink_checked
    ldr w2, [x1, #0xb0]
    mov w3, #0x14af
    cmp w2, w3
    b.ne fail
    ldr w2, [x1, #0xb4]
    cmp w2, #1
    b.ne fail
    ldr w2, [x1, #0xb8]
    cmp w2, #0x21
    b.ne fail
reset_sink_checked:
    str w0, [x5, #44]
    ldr w0, [x5, #32]
    add w0, w0, #1
    str w0, [x5, #32]
    mov x0, #1 << 13
    msr hcr_el2, x0
    b resume
cache_begin:
    mov w0, #1
    str w0, [x5]
    mov x0, #1 << 22
    msr hcr_el2, x0
    b resume
wfi_begin:
    mov w0, #2
    str w0, [x5]
    mov x0, #1 << 13
    msr hcr_el2, x0
    b resume
guard_begin:
    mov w0, #3
    str w0, [x5]
    mov x0, #1 << 14
    msr hcr_el2, x0
    b resume
reset_begin:
    mov w0, #4
    str w0, [x5]
    msr hcr_el2, xzr
    b resume
all_traps_off:
    str wzr, [x5]
    msr hcr_el2, xzr
    b resume
cache_operation:
    ldr w0, [x5]
    cmp w0, #1
    b.ne fail
    mrs x1, elr_el2
    ldr w0, [x1]
    and w0, w0, #0x0fffffff
    movz w2, #0xef5a
    movk w2, #0x0e07, lsl #16
    cmp w0, w2
    b.eq clean_operation
    add w2, w2, #4
    cmp w0, w2
    b.ne fail
    ldr w0, [x5, #20]
    add w0, w0, #1
    str w0, [x5, #20]
    b record_operand
clean_operation:
    ldr w0, [x5, #16]
    add w0, w0, #1
    str w0, [x5, #16]
record_operand:
    /* A32 SVC LR is banked into A64 X18 at the EL2 transition. */
    ldr w2, [sp, #144]
    ldr w0, [x5, #4]
    add w0, w0, #1
    str w0, [x5, #4]
    ldr w0, [x5, #8]
    eor w0, w0, w2
    str w0, [x5, #8]
    ldr w0, [x5, #12]
    add w0, w0, w2
    str w0, [x5, #12]
    add x1, x1, #4
    msr elr_el2, x1
    b resume
wait_operation:
    ldr w2, [x5]
    cmp w2, #2
    b.eq ordinary_wfi
    cmp w2, #3
    b.eq guarded_wfe
    cmp w2, #4
    b.ne fail
    tbnz x0, #0, fail
    ldr w0, [x5, #32]
    cbz w0, fail
    b redirect
ordinary_wfi:
    tbnz x0, #0, fail
    ldr w0, [x5, #24]
    add w0, w0, #1
    str w0, [x5, #24]
    mrs x0, elr_el2
    add x0, x0, #4
    msr elr_el2, x0
    b resume
guarded_wfe:
    tbz x0, #0, fail
    mrs x0, elr_el2
    ldr w1, [x5, #40]
    cmp x0, x1
    b.ne fail
    ldr w0, [x5, #28]
    add w0, w0, #1
    str w0, [x5, #28]
redirect:
    ldr w0, [x5, #36]
    cbz w0, fail
    msr elr_el2, x0
    str wzr, [x5]
    msr hcr_el2, xzr
resume:
    isb
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    ldr x30, [sp, #240]
    add sp, sp, #256
    eret
fail:
    ldr x0, =failure
    mov x1, #0x09000000
1:  ldrb w2, [x0], #1
    cbz w2, 2f
    str w2, [x1]
    b 1b
2:  b 2b
failure: .asciz "A53_LIFECYCLE_EL2_FAIL\n"
