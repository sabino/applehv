/* SPDX-License-Identifier: MIT */
/* Freestanding ARM EABI byte-copy helpers emitted by clang for the bounded
 * contact structures. These never touch firmware or device memory. */
.syntax unified
.arm
.text
.align 2
.global __aeabi_memclr
.global __aeabi_memclr4
.global __aeabi_memclr8
.type __aeabi_memclr, %function
.type __aeabi_memclr4, %function
.type __aeabi_memclr8, %function
__aeabi_memclr:
__aeabi_memclr4:
__aeabi_memclr8:
    mov r2, #0
1:
    cmp r1, #0
    bxeq lr
    strb r2, [r0], #1
    subs r1, r1, #1
    b 1b

.align 2
.global __aeabi_memcpy
.global __aeabi_memcpy4
.global __aeabi_memcpy8
.type __aeabi_memcpy, %function
.type __aeabi_memcpy4, %function
.type __aeabi_memcpy8, %function
__aeabi_memcpy:
__aeabi_memcpy4:
__aeabi_memcpy8:
2:
    cmp r2, #0
    bxeq lr
    ldrb r3, [r1], #1
    strb r3, [r0], #1
    subs r2, r2, #1
    b 2b

/* Clang uses memmove for the portable USB guard's small callback structure.
 * Honor overlap so this remains a general EABI helper. */
.align 2
.global __aeabi_memmove
.global __aeabi_memmove4
.global __aeabi_memmove8
.type __aeabi_memmove, %function
.type __aeabi_memmove4, %function
.type __aeabi_memmove8, %function
__aeabi_memmove:
__aeabi_memmove4:
__aeabi_memmove8:
    cmp r0, r1
    bls __aeabi_memcpy
    add r3, r1, r2
    cmp r0, r3
    bhs __aeabi_memcpy
    add r0, r0, r2
    mov r1, r3
3:
    cmp r2, #0
    bxeq lr
    ldrb r3, [r1, #-1]!
    strb r3, [r0, #-1]!
    subs r2, r2, #1
    b 3b
