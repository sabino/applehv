/* SPDX-License-Identifier: MIT; original synthetic policy ABI probe. */
.syntax unified
.arm
.section .text.boot, "ax"
.global a32_start
a32_start:
    ldr sp, =0x407f0000
    ldr r0, =vectors
    mcr p15, 0, r0, c12, c0, 0
    ldr r0, =partition_probe_main
    blx r0
1:  b 1b
.balign 32
vectors:
.rept 8
    b fault
.endr
fault:
    ldr r0, =fault_message
    ldr r1, =0x09000000
1:  ldrb r2, [r0], #1
    cmp r2, #0
    beq 2f
    str r2, [r1]
    b 1b
2:  b 2b
fault_message: .asciz "PARTITION_POLICY_CPU_FAULT\n"

.thumb
.balign 4
.global partition_probe_invoke
.type partition_probe_invoke, %function
.thumb_func
partition_probe_invoke:
    push.w {r4-r11, lr}
    ldr r3, =saved_host_sp
    str sp, [r3]
    ldr r3, =saved_output
    str r1, [r3]
    mov sp, r2
    ldr r3, [r0, #56]
    ldr lr, [r0, #52]
    msr apsr_nzcvqg, r3
    ldm.w r0, {r0-r12}
    /* Same non-linking entry as the private caller's four-byte branch. */
    b.w ahv_partition_policy_entry

.global ahv_partition_policy_resume
.type ahv_partition_policy_resume, %function
.thumb_func
ahv_partition_policy_resume:
    push.w {r0-r12, lr}
    mrs r2, apsr
    ldr r1, =saved_output
    ldr r1, [r1]
    str r2, [r1, #56]
    add.w r2, sp, #56
    str r2, [r1, #60]
    mov r0, sp
    movs r2, #14
1:  ldr r3, [r0], #4
    str r3, [r1], #4
    subs r2, r2, #1
    bne 1b
    ldr r0, =saved_host_sp
    ldr sp, [r0]
    pop.w {r4-r11, pc}
.size partition_probe_invoke, .-partition_probe_invoke
.balign 4
.bss
.balign 4
saved_host_sp: .space 4
saved_output: .space 4
