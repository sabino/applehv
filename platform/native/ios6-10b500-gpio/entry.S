/* SPDX-License-Identifier: MIT */
.syntax unified
/* Linker-script absolute symbols alone are NOTYPE. Give these exact-build
 * ARM routines their real function state so Thumb call relocations use BLX.
 * This emits symbol metadata only, no copied Apple instruction bytes. */
.arm
.global xnu_lock
.type xnu_lock, %function
.set xnu_lock, 0x800811d0
.global xnu_unlock
.type xnu_unlock, %function
.set xnu_unlock, 0x80081380
.thumb
.section .text.gpio_entry, "ax"
.global ios6_gpio_entry
.type ios6_gpio_entry, %function
.thumb_func
ios6_gpio_entry:
    b.w ios6_gpio_start
