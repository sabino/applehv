/* SPDX-License-Identifier: MIT; actual immutable EL2 policy readback. */
.text
.balign 4
.global ahv_a53_capture_el2_receipt
.type ahv_a53_capture_el2_receipt,%function
ahv_a53_capture_el2_receipt:
    mrs x1, CurrentEL
    cmp x1, #8
    b.ne .Lreceipt_bad
    cbz x0, .Lreceipt_bad
    tst x0, #63
    b.ne .Lreceipt_bad
    str wzr, [x0, #44]
    mrs x1, hcr_el2
    str w1, [x0, #32]
    mrs x1, cptr_el2
    str w1, [x0, #36]
    mrs x1, hstr_el2
    str w1, [x0, #40]
    dsb sy
    movz w1, #0x3345
    movk w1, #0x4135, lsl #16
    str w1, [x0, #44]
    dc cvac, x0
    dsb sy
    isb
    mov w0, #0
    ret
.Lreceipt_bad:
    mov w0, #-1
    ret
.size ahv_a53_capture_el2_receipt,.-ahv_a53_capture_el2_receipt
