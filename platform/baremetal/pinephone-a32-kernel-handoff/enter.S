/* SPDX-License-Identifier: MIT */
.syntax unified
.arm
.text
.global a32_kernel_enter
.type a32_kernel_enter, %function
a32_kernel_enter:
    dsb sy
    isb
    bx r1   /* r0 retains the boot-argument pointer. Kernel owns the next SP. */
