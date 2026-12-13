/* SPDX-License-Identifier: MIT; original QEMU-only EL1 harness. */
.syntax unified
.arch armv8-a
.arm
.section .text.boot,"ax"
.global a32_start
a32_start:
    ldr sp,=0x50510000
    ldr r0,=vectors
    mcr p15,0,r0,c12,c0,0
    ldr r0,=__bss_start
    ldr r1,=__bss_end
    mov r2,#0
1:  cmp r0,r1
    strlo r2,[r0],#4
    blo 1b
    bl sensor_span_cpu_main
    b unexpected
.text
.global sensor_span_fixture_enable
sensor_span_fixture_enable:
    dsb sy
    mcr p15,0,r0,c2,c0,0
    mcr p15,0,r0,c2,c0,1
    mov r0,#2
    mcr p15,0,r0,c2,c0,2
    mov r0,#1
    mcr p15,0,r0,c3,c0,0
    ldr r0,=0x00c50839 /* M=1, cache off, XP/RES1=1, AFE/WXN/UWXN=0. */
    mcr p15,0,r0,c1,c0,0
    isb
    cpsie i
    bx lr
.global sensor_span_fixture_sync
sensor_span_fixture_sync:
    dsb sy
    mov r0,#0
    mcr p15,0,r0,c8,c7,0
    dsb sy
    isb
    bx lr
.global sensor_span_fixture_call
sensor_span_fixture_call:
    push {r4,r5,r9,lr}
    ldr r9,=0x55667788
    mov r0,#0
    bl ahv_sensor_span_guard
    ldr r1,=0x55667788
    cmp r9,r1
    bne unexpected
    pop {r4,r5,r9,pc}
.balign 32
vectors:
.rept 8
    b unexpected
.endr
unexpected:
    ldr r0,=0x09000000
    mov r1,#'!'
    str r1,[r0]
    b unexpected
