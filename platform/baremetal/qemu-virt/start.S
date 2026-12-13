/* SPDX-License-Identifier: MIT */
.section .text.boot, "ax"
.global _start
.type _start, %function
_start:
    msr daifset, #0xf
    mrs x0, mpidr_el1
    and x0, x0, #0xff
    cbnz x0, park
    ldr x0, =__stack_top
    mov sp, x0
    ldr x0, =__bss_start
    ldr x1, =__bss_end
zero_bss:
    cmp x0, x1
    b.hs call_probe
    str xzr, [x0], #8
    b zero_bss
call_probe:
    bl probe_main
park:
    wfe
    b park
.size _start, .-_start
