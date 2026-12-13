/* SPDX-License-Identifier: MIT
 * Synthetic 4A102-style action receiver. It records raw inputs and clobbers r9.
 */
.syntax unified
.arm
.text
.align 2
.global legacy_capture_receiver
.type legacy_capture_receiver, %function
legacy_capture_receiver:
    ldr r12, =legacy_capture
    str r0, [r12, #0]
    str r1, [r12, #4]
    str r2, [r12, #8]
    str r3, [r12, #12]
    ldr r0, [sp]
    str r0, [r12, #16]
    ldr r9, =0xfedcba98
    bx lr
.size legacy_capture_receiver, .-legacy_capture_receiver

.thumb
.align 2
.global legacy_thumb_capture_receiver
.type legacy_thumb_capture_receiver, %function
.thumb_func
legacy_thumb_capture_receiver:
    ldr r12, =legacy_capture
    str r0, [r12, #0]
    str r1, [r12, #4]
    str r2, [r12, #8]
    str r3, [r12, #12]
    ldr r0, [sp]
    str r0, [r12, #16]
    ldr r9, =0xfedcba98
    bx lr
.size legacy_thumb_capture_receiver, .-legacy_thumb_capture_receiver
