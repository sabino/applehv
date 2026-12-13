/* SPDX-License-Identifier: MIT */
.syntax unified
.thumb
.section .text.buttons_entry, "ax"
.global ios6_buttons_entry
.type ios6_buttons_entry, %function
.thumb_func
ios6_buttons_entry:
    b.w ios6_buttons_start
