/* SPDX-License-Identifier: MIT
 * Diagnostic only: report deep sleep entry and keep the clock observable.
 * The linker supplies the original serial, clock and sleep addresses.
 */
.syntax unified
.arm

.section .text, "ax", %progbits
.global ahv_sleep_entry
.type ahv_sleep_entry, %function
ahv_sleep_entry:
    push {r0-r5, r12, lr}
    ldr r4, =ahv_sleep_seen
    ldr r0, [r4]
    cmp r0, #0
    bne 1f
    mov r0, #1
    str r0, [r4]
    ldr r0, =ahv_sleep_message
    bl ahv_uart_line
1:  pop {r0-r5, r12, lr}
    /* Replay the caller-supplied displaced instruction, then continue sleep.
     * Returning from this CPU-off path causes XNU's zombie-processor panic. */
    .word ahv_original_sleep_instruction
    b ahv_original_sleep_continuation

.global ahv_clock_heartbeat
.type ahv_clock_heartbeat, %function
ahv_clock_heartbeat:
    push {r0-r8, lr}
    /* Do not use the serial callback until the console has printed once. */
    ldr r0, =ahv_console_ready
    ldr r0, [r0]
    ldr r1, =0x31504352
    cmp r0, r1
    bne 2f
    /* The A64 physical counter continues during this diagnostic sleep. */
    mrrc p15, 0, r4, r5, c14
    ldr r6, =ahv_next_heartbeat
    ldr r0, [r6]
    ldr r1, [r6, #4]
    cmp r5, r1
    blo 2f
    bhi 1f
    cmp r4, r0
    blo 2f
1:  ldr r2, =480000000       /* 20 seconds at the measured 24 MHz. */
    adds r0, r4, r2
    adc r1, r5, #0
    str r0, [r6]
    str r1, [r6, #4]
    ldr r0, =ahv_heartbeat_message
    bl ahv_uart_line
2:  pop {r0-r8, lr}
    b ahv_original_clock_handler

.type ahv_uart_line, %function
ahv_uart_line:
    push {r4, r5, r6, lr}
    mov r4, r0
    ldr r5, =ahv_serial_putc
3:  ldrb r0, [r4], #1
    cmp r0, #0
    beq 4f
    blx r5
    b 3b
4:  pop {r4, r5, r6, pc}

/* The automatic idle-sleep timer is Thumb code. Branching here preserves
 * its caller's LR, so this diagnostic can report the request and return
 * without entering the CPU-off routine. */
.balign 4
.thumb
.thumb_func
.global ahv_idle_timer_entry
.type ahv_idle_timer_entry, %function
ahv_idle_timer_entry:
    push {r0-r4, lr}
    ldr r4, =ahv_console_ready
    ldr r4, [r4]
    ldr r0, =0x31504352
    cmp r4, r0
    bne 5f
    ldr r4, =ahv_idle_seen
    ldr r0, [r4]
    cmp r0, #0
    bne 5f
    movs r0, #1
    str r0, [r4]
    ldr r0, =ahv_idle_message
    blx ahv_uart_line
5:  pop {r0-r4, pc}

.section .rodata, "a", %progbits
ahv_sleep_message:
    .asciz "AppleHV: deep sleep entry\n"
ahv_heartbeat_message:
    .asciz "AppleHV: alive\n"
ahv_idle_message:
    .asciz "AppleHV: idle sleep request\n"

.section .data, "aw", %progbits
.balign 8
ahv_sleep_seen:
    .word 0
ahv_next_heartbeat:
    .word 0, 0
ahv_idle_seen:
    .word 0
.global ahv_diagnostic_end
ahv_diagnostic_end:
