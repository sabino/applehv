/* SPDX-License-Identifier: MIT
 * Measured 10B500 clock callback ABI: r3 is the current per-CPU record.
 * Counter bias retains the shared contract; decrementer shadow moved to 0x74.
 */
.syntax unified
.thumb
.section .text.timer_entry, "ax"
.global ios6_timer_entry
.type ios6_timer_entry, %function
.thumb_func
ios6_timer_entry:
    b.w ios6_timer_init

.arm
.text
.global ios6_get_timebase
.type ios6_get_timebase, %function
ios6_get_timebase:
    isb
    mrrc p15, 0, r0, r1, c14
    ldr r2, [r3, #0x54]
    adds r0, r0, r2
    ldr r2, [r3, #0x58]
    adc r1, r1, r2
    bx lr

.global ios6_get_decrementer
.type ios6_get_decrementer, %function
ios6_get_decrementer:
    mrc p15, 0, r0, c14, c2, 0
    bx lr

.global ios6_set_decrementer
.type ios6_set_decrementer, %function
ios6_set_decrementer:
    str r0, [r3, #0x74]
    mcr p15, 0, r0, c14, c2, 0
    mov r1, #1
    mcr p15, 0, r1, c14, c2, 1
    isb
    bx lr

.global ios6_unexpected_fiq
.type ios6_unexpected_fiq, %function
ios6_unexpected_fiq:
1:  wfe
    b 1b
