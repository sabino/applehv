/* SPDX-License-Identifier: MIT
 * EABI callers for the measured legacy completion action ABI.
 */
.syntax unified
.arm
.text
.align 2

.global abi_call_bridge
.type abi_call_bridge, %function
abi_call_bridge:
    push {r4-r11, lr}
    sub sp, sp, #4
    ldr r9, =0x13579bdf
    sub sp, sp, #8
    ldr r0, =0x11223344
    ldr r1, =legacy_capture_receiver
    ldr r2, =0x55667788
    ldr r3, =0x89abcdef
    ldr r4, =0x9abcdef0
    str r4, [sp]
    ldr r4, =0x12345678
    str r4, [sp, #4]
    bl ahv_legacy_storage_complete
    add sp, sp, #8
    ldr r12, =abi_r9_observed
    str r9, [r12]
    add sp, sp, #4
    pop {r4-r11, lr}
    bx lr
.size abi_call_bridge, .-abi_call_bridge

.global abi_call_thumb_bridge
.type abi_call_thumb_bridge, %function
abi_call_thumb_bridge:
    push {r4-r11, lr}
    sub sp, sp, #4
    ldr r9, =0x0badc0de
    sub sp, sp, #8
    ldr r0, =0x11223344
    ldr r1, =legacy_thumb_capture_receiver
    ldr r2, =0x55667788
    ldr r3, =0x89abcdef
    ldr r4, =0x9abcdef0
    str r4, [sp]
    ldr r4, =0x12345678
    str r4, [sp, #4]
    bl ahv_legacy_storage_complete
    add sp, sp, #8
    ldr r12, =abi_thumb_r9_observed
    str r9, [r12]
    add sp, sp, #4
    pop {r4-r11, lr}
    bx lr
.size abi_call_thumb_bridge, .-abi_call_thumb_bridge

.global abi_call_null
.type abi_call_null, %function
abi_call_null:
    push {r4-r11, lr}
    sub sp, sp, #4
    ldr r9, =0x2468ace0
    sub sp, sp, #8
    ldr r0, =0x01020304
    mov r1, #0
    ldr r2, =0x05060708
    ldr r3, =0x11121314
    ldr r4, =0x21222324
    str r4, [sp]
    ldr r4, =0x31323334
    str r4, [sp, #4]
    bl ahv_legacy_storage_complete
    add sp, sp, #8
    ldr r12, =abi_null_r9_observed
    str r9, [r12]
    add sp, sp, #4
    pop {r4-r11, lr}
    bx lr
.size abi_call_null, .-abi_call_null

.global abi_call_direct_eabi
.type abi_call_direct_eabi, %function
abi_call_direct_eabi:
    push {r4-r11, lr}
    sub sp, sp, #4
    sub sp, sp, #8
    ldr r0, =0x11223344
    ldr r1, =0x55667788
    ldr r2, =0x89abcdef
    ldr r3, =0xdeadbeef          /* Defined skipped r3 for aligned uint64. */
    ldr r4, =0x9abcdef0          /* Ordinary EABI stack pair: low, high. */
    str r4, [sp]
    ldr r4, =0x12345678
    str r4, [sp, #4]
    ldr r12, =legacy_capture_receiver
    blx r12
    add sp, sp, #8
    add sp, sp, #4
    pop {r4-r11, lr}
    bx lr
.size abi_call_direct_eabi, .-abi_call_direct_eabi
