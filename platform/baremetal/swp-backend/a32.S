/* SPDX-License-Identifier: MIT; original user traps and exception frame. */
.syntax unified
.arch armv8-a
.arm
/* QEMU 11.1.1 executes SWP even for its A53 model. The UDF marker creates
 * a real EL0 exception; this ORIGINAL FIXTURE alone points its saved PC
 * at the following SWP word before invoking the production decoder. */
.macro probe_swp encoding
    .word 0xe7f001f0
    .word \encoding
.endm
.section .text.boot,"ax"
.global a32_start
a32_start:
    cps #0x1b
    ldr sp, =0x4050e000
    cps #0x17
    ldr sp, =0x4050c000
    cps #0x13
    ldr sp, =0x40510000
    ldr r0, =vectors
    mcr p15, 0, r0, c12, c0, 0
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
1:  cmp r0, r1
    strlo r2, [r0], #4
    blo 1b
    bl probe_main
    ldr r0, =user_start
    mov r1, #0x10 /* User ARM, IRQ/FIQ clear; no interrupt source enabled. */
    msr spsr_cxsf, r1
    movs pc, r0

.text
.global probe_enable_mmu
probe_enable_mmu:
    dsb sy
    mcr p15, 0, r0, c2, c0, 0
    mcr p15, 0, r0, c2, c0, 1
    mov r1, #1 /* Domain 0 client, AP permissions enforced. */
    mcr p15, 0, r1, c3, c0, 0
    mov r1, #0
    mcr p15, 0, r1, c8, c7, 0
    dsb sy
    isb
    mrc p15, 0, r1, c1, c0, 0
    orr r1, r1, #0x1000
    orr r1, r1, #5
    mcr p15, 0, r1, c1, c0, 0
    isb
    bx lr

.global probe_sync_tables
probe_sync_tables:
    dsb sy
    /* Tables are cacheable and TTBR walks are noncacheable in this probe.
     * Clean the changed descriptor line before invalidating the TLB. */
    mcr p15, 0, r0, c7, c10, 1
    dsb sy
    mov r0, #0
    mcr p15, 0, r0, c8, c7, 0
    dsb sy
    isb
    bx lr

.global probe_read_cpsr
probe_read_cpsr:
    mrs r0, cpsr
    bx lr

.global probe_call_bridge
probe_call_bridge:
    push {r4-r11, lr}
    mov r4, sp
    bic sp, sp, #7
    tst r1, #1
    subne sp, sp, #4 /* Exercise both incoming SP mod 8 values. */
    mov r5, sp
    mov r6, #6
    mov r7, #7
    mov r8, #8
    mov r9, #9
    mov r10, #10
    mov r11, #11
    mov r1, #0x66 /* Original second argument must survive stock fallback. */
    bl ahv_swp_bridge_entry
    cmp sp, r5
    cmpeq r6, #6
    cmpeq r7, #7
    cmpeq r8, #8
    cmpeq r9, #9
    cmpeq r10, #10
    cmpeq r11, #11
    bne unexpected
    mov sp, r4
    pop {r4-r11, pc}

user_start:
    ldr sp, =0x40508000
    mov r4, #4
    mov r5, #5
    mov r6, #6
    mov r7, #7
    mov r8, #8
    mov r9, #9
    mov r11, #11
    mov r12, #12
    ldr r0, =0x10000000
    ldr r1, =0xabcdef12
    ldr r2, =0xdeadbeef
    mov r10, #1
#ifdef AHV_SWP_PROBE_UNEXPECTED_UNDEF
    .word 0xe7f000f0 /* Negative control must fail the original test OS. */
#endif
    probe_swp 0xe1002091 /* SWP r2,r1,[r0], decoded but not run by QEMU. */
    add r0, r0, #3
    mov r10, #2
    probe_swp 0xe1402091 /* SWPB r2,r1,[r0]. */
#ifndef AHV_SWP_PROBE_FORCE_RETRY
    ldr r0, =0x10100000
    mov r10, #3
    probe_swp 0xe1002091 /* COW preflight fails; test stub retries marker. */
    ldr r0, =0x10200000
    mov r10, #4
    probe_swp 0xe1002091
    ldr r0, =0x10300000
    mov r10, #5
    probe_swp 0xe1002091
    ldr r0, =0x10400000
    mov r10, #6
    probe_swp 0xe1002091
    ldr r0, =0x10500000
    mov r10, #7
    probe_swp 0xe1002091
    ldr r0, =0x10600000
    mov r10, #8
    probe_swp 0xe1002091
#endif
    svc #0
    b unexpected

.balign 32
vectors:
    b unexpected
    b undefined
    b supervisor
    b unexpected
    b unexpected
    b unexpected
    b unexpected
    b unexpected
undefined:
    sub sp, sp, #80
    stmia sp, {r0-r12}
    add r0, sp, #52
    stmia r0, {sp, lr}^
    nop
    sub r0, lr, #4
    str r0, [sp, #60]
    mrs r0, spsr
    str r0, [sp, #64]
    mov r0, #0x55
    str r0, [sp, #68]
    str r0, [sp, #72]
    str r0, [sp, #76]
    mov r0, sp
    bl probe_undefined
    add r0, sp, #52
    ldmia r0, {sp, lr}^
    nop
    ldr r0, [sp, #64]
    msr spsr_cxsf, r0
    ldr lr, [sp, #60]
    ldmia sp, {r0-r12}
    add sp, sp, #80
    movs pc, lr
supervisor:
    bl probe_finish
unexpected:
    ldr r0, =unexpected_message
    b probe_fail
.section .rodata,"a"
unexpected_message: .asciz "UNEXPECTED_EXCEPTION_OR_ABI"
.section .note.GNU-stack,"",%progbits
