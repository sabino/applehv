/* SPDX-License-Identifier: MIT
 * Explicit diagnostic before the unchanged reset qualifier. No stack, no
 * shared-cache text, no watchdog arming and no exception-register writes.
 * The post-drain caller has already armed its final reset fallback.
 */
.section .text,"ax",%progbits
.balign 4
.global ahv_el2_reset_trace
.type ahv_el2_reset_trace,%function
ahv_el2_reset_trace:
    mov x19,x0
    mrs x20,esr_el2
    mrs x21,spsr_el2
    mrs x27,hcr_el2
    mrs x28,vbar_el2
    mrs x29,elr_el2
    movz x16,#0x8000
    movk x16,#0x01c2,lsl #16 /* Existing PinePhone UART0. */
    adr x0,.Lprefix
    bl .Lstring
    mov x0,x20
    bl .Lhex
    adr x0,.Lspsr
    bl .Lstring
    mov x0,x21
    bl .Lhex
    adr x0,.Lrequest
    bl .Lstring
    mov x0,x19
    bl .Lhex
    adr x0,.Lhcr
    bl .Lstring
    mov x0,x27
    bl .Lhex
    adr x0,.Lvbar
    bl .Lstring
    mov x0,x28
    bl .Lhex
    adr x0,.Lelr
    bl .Lstring
    mov x0,x29
    bl .Lhex
    mov w0,#13
    bl .Lchar
    mov w0,#10
    bl .Lchar
#ifdef AHV_EL2_TRACE_PSCI_VERSION
    /* Only the qualified final reset request may query firmware. A current
     * EL2 synchronous fault must print once and retain the old rejection. */
    and w1,w20,#0xfe00ffff
    movz w2,#0x5253
    movk w2,#0x4a00,lsl #16
    cmp w1,w2
    b.ne .Ldispatch
    and w1,w21,#0x1f
    cmp w1,#0x13
    b.ne .Ldispatch
    movz w2,#0x5652
    movk w2,#0x4148,lsl #16
    cmp w19,w2
    b.ne .Ldispatch
    adr x0,.Lversion_call
    bl .Lstring
    movz w0,#0
    movk w0,#0x8400,lsl #16 /* Read-only PSCI_VERSION diagnostic. */
    smc #0
    mov x26,x0
    movz x16,#0x8000
    movk x16,#0x01c2,lsl #16
    adr x0,.Lversion_return
    bl .Lstring
    mov x0,x26
    bl .Lhex
    mov w0,#13
    bl .Lchar
    mov w0,#10
    bl .Lchar
.Ldispatch:
#endif
    mov x0,x19
    b ahv_el2_a32_reset
.size ahv_el2_reset_trace,.-ahv_el2_reset_trace

.Lchar:
    mov x24,#4096
1:  ldr w17,[x16,#0x14]
    tbnz w17,#5,2f
    subs x24,x24,#1
    b.ne 1b
    ret /* Bounded failed logger cannot prevent the qualified reset. */
2:  str w0,[x16]
    ret
.Lstring:
    mov x25,x30
    mov x22,x0
3:  ldrb w0,[x22],#1
    cbz w0,4f
    bl .Lchar
    b 3b
4:  br x25
.Lhex:
    mov x25,x30
    mov w22,w0
    mov w23,#8
5:  lsr w0,w22,#28
    cmp w0,#10
    add w17,w0,#48
    add w0,w0,#87
    csel w0,w17,w0,lo
    bl .Lchar
    lsl w22,w22,#4
    subs w23,w23,#1
    b.ne 5b
    br x25
.Lprefix: .asciz "AHV_EL2_RESET esr="
.Lspsr: .asciz " spsr="
.Lrequest: .asciz " request="
.Lhcr: .asciz " hcr="
.Lvbar: .asciz " vbar="
.Lelr: .asciz " elr="
#ifdef AHV_EL2_TRACE_PSCI_VERSION
.Lversion_call: .asciz "AHV_EL2_PSCI version_call\r\n"
.Lversion_return: .asciz "AHV_EL2_PSCI version_return="
#endif
