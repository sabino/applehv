/* SPDX-License-Identifier: MIT; original privileged A32 synthetic callers. */
#include "layout.h"
.syntax unified
.arm
.section .text.boot,"ax",%progbits
.global a32_start
a32_start:
    ldr sp, =0x407f0000
    ldr r0, =a32_vectors
    mcr p15,0,r0,c12,c0,0
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    bl probe_main
    b probe_fail
.balign 32
a32_vectors:
.rept 8
    b probe_fail
.endr
.text
.global probe_preserved_abi
.type probe_preserved_abi,%function
probe_preserved_abi:
    push {r4-r12,lr}
    sub sp, sp, #24
    str r0, [sp]
    mrs r0, cpsr
    str r0, [sp, #4]
    mrc p15,2,r0,c0,c0,0
    str r0, [sp, #20]
    movw r0, #0
    movt r0, #0xa80a       /* NZCV=1010, Q=1, GE=1010. */
    msr cpsr_fs, r0
    mrs r0, cpsr
    str r0, [sp, #8]
    mov r1, #1
    mov r2, #2
    mov r3, #3
    mov r4, #4
    mov r5, #5
    mov r6, #6
    mov r7, #7
    mov r8, #8
    mov r9, #9
    mov r10, #10
    mov r11, #11
    mov r12, #12
    mov r0, #0
    adr lr, .Labi_return
    ldr pc, [sp]
.Labi_return:
    str r0, [sp, #12]
    mrs r0, cpsr
    str r0, [sp, #16]
    cmp r1, #1
    bne .Labi_bad
    cmp r2, #2
    bne .Labi_bad
    cmp r3, #3
    bne .Labi_bad
    cmp r4, #4
    bne .Labi_bad
    cmp r5, #5
    bne .Labi_bad
    cmp r6, #6
    bne .Labi_bad
    cmp r7, #7
    bne .Labi_bad
    cmp r8, #8
    bne .Labi_bad
    cmp r9, #9
    bne .Labi_bad
    cmp r10, #10
    bne .Labi_bad
    cmp r11, #11
    bne .Labi_bad
    cmp r12, #12
    bne .Labi_bad
    ldr r0, [sp, #8]
    ldr r1, [sp, #16]
    cmp r0, r1
    bne .Labi_bad
    mrc p15,2,r0,c0,c0,0
    ldr r1, [sp, #20]
    cmp r0, r1
    bne .Labi_bad
    ldr r0, [sp, #12]
    cmp r0, #0
    bne .Labi_bad
    b .Labi_done
.Labi_bad:
    mvn r0, #0
.Labi_done:
    ldr r1, [sp, #4]
    msr cpsr_fsxc, r1
    add sp, sp, #24
    pop {r4-r12,pc}
.size probe_preserved_abi,.-probe_preserved_abi

.global probe_guard
.type probe_guard,%function
probe_guard:
    push {r4,lr}
    ldr r1, =PROBE_MAIL
    adr r2, .Lguard_return
    str r2, [r1, #36]
    add r2, r0, #8
    str r2, [r1, #40]
    hvc #0x6104
    bx r0
.Lguard_return:
    mov r0, #0
    pop {r4,pc}
.size probe_guard,.-probe_guard

.global probe_reset
.type probe_reset,%function
probe_reset:
    push {r4,lr}
    ldr r1, =PROBE_MAIL
    adr r2, .Lreset_return
    str r2, [r1, #36]
    str r0, [r1, #48]
    hvc #0x6105
    bl ahv_a53_hvc_system_reset
    b probe_fail
.Lreset_return:
    mov r0, #0
    pop {r4,pc}
.size probe_reset,.-probe_reset
