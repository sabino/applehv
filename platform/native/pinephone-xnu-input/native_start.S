/* SPDX-License-Identifier: MIT */
/* The stock start waits on Samsung GPIO setup on this platform. Start the
 * pinned N45 HID object with a native polled backend instead. */
.syntax unified
.arm
.text
.global ahv_native_button_start
.type ahv_native_button_start, %function
ahv_native_button_start:
    push {r4-r6, lr}
    mov r4, r0
    ldr r2, =ahv_start_args
    str r0, [r2]
    str r1, [r2, #4]
    ldr r2, =ahv_start_stage
    mov r3, #1
    str r3, [r2]
    ldr r2, =ahv_start_enter_count
    ldr r3, [r2]
    add r3, r3, #1
    str r3, [r2]
    mov r0, r4
    bl ahv_native_button_ready
    ldr r2, =ahv_start_stage
    mov r3, #3
    str r3, [r2]
    pop {r4-r6, pc}
