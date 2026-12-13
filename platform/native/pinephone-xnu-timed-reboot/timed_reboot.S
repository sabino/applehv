/* One-shot diagnostic reboot through XNU's BSD shutdown path.
 *
 * The MMC bootstrap calls this wrapper after early timer initialization. A
 * delayed thread_call runs the callback later; no shutdown work runs in IRQ.
 * All ahv_*_target symbols are supplied by the exact-image builder.
 */
.syntax unified
.thumb
.section .text, "ax", %progbits

.thumb_func
.global ahv_timed_reboot_after_storage
ahv_timed_reboot_after_storage:
    push {r3-r7, lr}
    ldr r3, =ahv_reboot_status
    movs r2, #0x10                /* entered initializer */
    str r2, [r3]
    ldr r3, =ahv_mmc_nub_bootstrap_target
    blx r3                         /* displaced storage bootstrap */
    ldr r3, =ahv_reboot_status
    movs r2, #0x11                /* storage bootstrap returned */
    str r2, [r3]
#ifdef AHV_ANX_OFF
    /* Set output latches before muxing the ANX7688 control pins. */
    bl ahv_anx_off
#endif
#ifdef AHV_UART_REBOOT
    /* Poll UART0 from a delayed thread call. The ordinary timer remains
     * armed during qualification; remote-only builds skip it on success. */
    bl ahv_uart_reboot_init
#ifdef AHV_UART_REBOOT_ONLY
    cmp r0, #0
    bne.w 2f
#endif
#endif

    ldr r0, =ahv_timed_reboot_callback
    movs r1, #0
    ldr r3, =ahv_thread_call_allocate_target
    blx r3
    cmp r0, #0
    beq.w 1f
    mov r4, r0
    ldr r0, =ahv_reboot_seconds
    ldr r1, =1000000000          /* NSEC_PER_SEC */
    ldr r2, =ahv_reboot_deadline
    ldr r3, =ahv_clock_interval_to_deadline_target
    blx r3
    mov r0, r4
    ldr r3, =ahv_reboot_deadline
    ldr r1, [r3]                  /* this ARMv6 XNU passes uint64 in r1:r2 */
    ldr r2, [r3, #4]
    ldr r7, =ahv_thread_call_enter_delayed_target
    blx r7
    ldr r3, =ahv_reboot_status
    movs r2, #1
    str r2, [r3]
#ifdef AHV_HEADLESS_BACKLIGHT
    /* Independent delayed callback, after the early Apple logo interval. */
    ldr r0, =ahv_backlight_callback
    movs r1, #0
    ldr r3, =ahv_thread_call_allocate_target
    blx r3
    cbz r0, 3f
    mov r5, r0
    ldr r0, =ahv_backlight_seconds
    ldr r1, =1000000000
    ldr r2, =ahv_backlight_deadline
    ldr r3, =ahv_clock_interval_to_deadline_target
    blx r3
    mov r0, r5
    ldr r3, =ahv_backlight_deadline
    ldr r1, [r3]
    ldr r2, [r3, #4]
    ldr r7, =ahv_thread_call_enter_delayed_target
    blx r7
    b 4f
3:  ldr r0, =ahv_backlight_schedule_failed_message
    ldr r3, =ahv_print_string_target
    blx r3
4:
#endif
#ifdef AHV_PMIC_SCHEDULE
    /* PMIC work runs only from delayed kernel thread calls, never IRQ. */
    ldr r0, =ahv_pmic_early_seconds
    ldr r1, =ahv_pmic_early_deadline
    bl ahv_schedule_pmic_probe
#ifndef AHV_PMIC_EARLY_ONLY
    ldr r0, =ahv_pmic_monitor_seconds
    ldr r1, =ahv_pmic_monitor_deadline
    bl ahv_schedule_pmic_probe
#endif
#endif
    b 2f
1:  ldr r3, =ahv_reboot_status
    movs r2, #3                   /* allocation failed; no reboot scheduled */
    str r2, [r3]
2:  pop {r3-r7, pc}

#ifdef AHV_PMIC_SCHEDULE
.thumb_func
ahv_schedule_pmic_probe:
    push {r4-r7, lr}
    sub sp, sp, #4
    mov r4, r0
    mov r5, r1
    ldr r0, =ahv_pmic_callback
    movs r1, #0
    ldr r3, =ahv_thread_call_allocate_target
    blx r3
    cbz r0, 1f
    mov r6, r0
    mov r0, r4
    ldr r1, =1000000000
    mov r2, r5
    ldr r3, =ahv_clock_interval_to_deadline_target
    blx r3
    mov r0, r6
    ldr r1, [r5]
    ldr r2, [r5, #4]
    ldr r3, =ahv_thread_call_enter_delayed_target
    blx r3
    b 2f
1:  ldr r0, =ahv_pmic_schedule_failed_message
    ldr r3, =ahv_print_string_target
    blx r3
2:  add sp, sp, #4
    pop {r4-r7, pc}
#endif

#ifdef AHV_ANX_OFF
.thumb_func
ahv_anx_off:
    push {r4-r7, lr}
    sub sp, sp, #4
    /* PD10=1 disables active-low enable; PD6/9/11=0. Preserve other pins. */
    movs r0, #0
    ldr r1, =0x01c2087c         /* PD_DATA */
    ldr r3, =ahv_board_read32_target
    blx r3
    ldr r4, =0x00000e40         /* PD6, PD9, PD10, PD11 */
    bic r2, r0, r4
    orr r2, r2, #0x400
    movs r0, #0
    ldr r1, =0x01c2087c
    ldr r3, =ahv_board_write32_target
    blx r3
    dsb sy
    movs r0, #0
    ldr r1, =0x01c2087c
    ldr r3, =ahv_board_read32_target
    blx r3
    and r0, r0, r4
    cmp r0, #0x400
    bne 9f

    movs r0, #0
    ldr r1, =0x01c2086c         /* PD_CFG0: PD6 */
    ldr r3, =ahv_board_read32_target
    blx r3
    bic r2, r0, #0x0f000000
    orr r2, r2, #0x01000000     /* GPIO output */
    movs r0, #0
    ldr r1, =0x01c2086c
    ldr r3, =ahv_board_write32_target
    blx r3
    dsb sy
    movs r0, #0
    ldr r1, =0x01c2086c
    ldr r3, =ahv_board_read32_target
    blx r3
    ubfx r0, r0, #24, #4
    cmp r0, #1
    bne 9f

    movs r0, #0
    ldr r1, =0x01c20870         /* PD_CFG1: PD9, PD10, PD11 */
    ldr r3, =ahv_board_read32_target
    blx r3
    ldr r4, =0x0000fff0
    bic r2, r0, r4
    ldr r4, =0x00001110
    orr r2, r2, r4
    movs r0, #0
    ldr r1, =0x01c20870
    ldr r3, =ahv_board_write32_target
    blx r3
    dsb sy
    movs r0, #0
    ldr r1, =0x01c20870
    ldr r3, =ahv_board_read32_target
    blx r3
    ldr r4, =0x0000fff0
    and r0, r0, r4
    ldr r4, =0x00001110
    cmp r0, r4
    bne 9f
    movs r0, #0
    ldr r1, =0x01c2087c
    ldr r3, =ahv_board_read32_target
    blx r3
    ldr r4, =0x00000e40
    and r0, r0, r4
    cmp r0, #0x400
    bne 9f
    ldr r0, =ahv_anx_off_ok_message
    b 10f
9:  ldr r0, =ahv_anx_off_fail_message
10: ldr r3, =ahv_print_string_target
    blx r3
    add sp, sp, #4
    pop {r4-r7, pc}
#endif

.thumb_func
.global ahv_timed_reboot_callback
ahv_timed_reboot_callback:
    push {r4, lr}
    ldr r4, =ahv_reboot_status
    movs r0, #2
    str r0, [r4]
    ldr r0, =ahv_reboot_message
    ldr r3, =ahv_print_string_target
    blx r3
    movs r0, #1                   /* RB_BOOT */
    movs r1, #0                   /* sync and clean unmount */
    movs r2, #0                   /* no command */
    ldr r3, =ahv_bsd_boot_target
    blx r3
    ldr r0, =ahv_reboot_returned_message
    ldr r3, =ahv_print_string_target
    blx r3
    pop {r4, pc}

#ifdef AHV_UART_REBOOT
/* UART0 is the existing Omega console, not a guest shell. Poll its receive
 * FIFO without installing an interrupt handler or disturbing TX setup. */
.thumb_func
ahv_uart_reboot_init:
    push {r4-r7, lr}
    sub sp, sp, #4
    ldr r0, =0x01c28000
    ldr r1, =0x1000
    ldr r3, =ahv_ml_io_map_target
    blx r3
    cmp r0, #0
    beq.w 8f
    mov r4, r0
    ldr r1, =0x01c28000
    ldr r2, =0x01c29000
    movs r3, #3                  /* Device mapping, as for the PMIC probe */
    ldr r7, =ahv_pmap_map_bd_target
    blx r7
    add.w r5, r4, #0x1000
    cmp r0, r5
    bne 8f
    /* The UART0 RX line is A64 GIC SPI 32. U-Boot can leave it enabled,
     * while this XNU adapter only handles the timer and SGI. A received
     * byte otherwise parks the CPU in the unexpected-IRQ loop before our
     * thread call can read it. Keep the polled console's IRQ masked. */
    ldr r0, =0x01c81000
    ldr r1, =0x1000
    ldr r3, =ahv_ml_io_map_target
    blx r3
    cmp r0, #0
    beq.w 8f
    mov r6, r0
    ldr r1, =0x01c81000
    ldr r2, =0x01c82000
    movs r3, #3
    ldr r7, =ahv_pmap_map_bd_target
    blx r7
    add.w r5, r6, #0x1000
    cmp r0, r5
    bne 8f
    ldr r5, [r6, #0x104]       /* Capture pre-mask state for diagnosis. */
    movs r0, #1
    str r0, [r6, #0x184]       /* GICD_ICENABLER1, SPI 32 */
    dsb sy
    ldr r2, [r6, #0x104]       /* GICD_ISENABLER1 */
    tst r2, #1
    bne 8f
    /* U-Boot leaves UART0 IER=1 on the phone. The Apple uart0 node is
     * disabled for this native build, so polling owns RX and no UART IRQ
     * source is needed. Clear IER after masking SPI 32, then report it. */
    movs r3, #0
    str r3, [r4, #4]
    dsb sy
    ldr r3, [r4, #4]
    ldr r0, =ahv_uart_irq_message
    mov r1, r5
    ldr r7, =ahv_kernel_printf_target
    blx r7
    ldr r0, =ahv_uart_gicd
    str r6, [r0]
    ldr r0, =ahv_uart_reboot_poll
    movs r1, #0
    ldr r3, =ahv_thread_call_allocate_target
    blx r3
    cmp r0, #0
    beq.w 8f
    ldr r1, =ahv_uart_poll_call
    str r0, [r1]
    ldr r1, =ahv_uart_registers
    str r4, [r1]
    bl ahv_uart_poll_schedule
    ldr r3, =ahv_reboot_status
    movs r2, #0x21              /* UART command listener armed */
    str r2, [r3]
    ldr r0, =ahv_uart_ready_message
    ldr r3, =ahv_print_string_target
    blx r3
    movs r0, #1
    b 9f
8:  ldr r0, =ahv_uart_failed_message
    ldr r3, =ahv_print_string_target
    blx r3
    movs r0, #0
9:  add sp, sp, #4
    pop {r4-r7, pc}

.thumb_func
ahv_uart_poll_schedule:
    push {r4, lr}
    movs r0, #250
    ldr r1, =1000000           /* microsecond interval, 250 ms */
    ldr r2, =ahv_uart_poll_deadline
    ldr r3, =ahv_clock_interval_to_deadline_target
    blx r3
    ldr r4, =ahv_uart_poll_call
    ldr r0, [r4]
    ldr r3, =ahv_uart_poll_deadline
    ldr r1, [r3]
    ldr r2, [r3, #4]
    ldr r3, =ahv_thread_call_enter_delayed_target
    blx r3
    pop {r4, pc}

.thumb_func
ahv_uart_reboot_poll:
    push {r3-r7, lr}
    bl ahv_uart_irq_report
    ldr r4, =ahv_uart_registers
    ldr r4, [r4]
    movs r5, #32               /* bounded FIFO drain per callback */
1:  ldr r0, [r4, #0x14]        /* 16550 LSR, bit 0: data ready */
    tst r0, #1
    beq 2f
    ldr r0, [r4]               /* RBR; reading consumes one byte */
    uxtb r0, r0
    bl ahv_uart_reboot_feed
    cmp r0, #0
    bne 3f
    subs r5, r5, #1
    bne 1b
2:  bl ahv_uart_poll_schedule
    pop {r3-r7, pc}
3:  ldr r0, =ahv_uart_accepted_message
    ldr r3, =ahv_print_string_target
    blx r3
    bl ahv_timed_reboot_callback /* this callback is a kernel thread */
    b 2b                       /* recover if BSD boot returns */

.thumb_func
ahv_uart_irq_report:
    push {r4, lr}
    ldr r0, =ahv_uart_gicd
    ldr r0, [r0]
    ldr r2, [r0, #0x104]
    tst r2, #1
    beq 1f
    movs r2, #1
    str r2, [r0, #0x184]
    dsb sy
    ldr r0, =ahv_uart_remask_count
    ldr r2, [r0]
    adds r2, r2, #1
    str r2, [r0]
1:  ldr r0, =ahv_unexpected_irq_id
    ldr r1, [r0]
    adds r2, r1, #1            /* initial sentinel is 0xffffffff */
    beq 2f
    ldr r0, =ahv_unexpected_irq_logged
    ldr r2, [r0]
    cbnz r2, 2f
    movs r2, #1
    str r2, [r0]
    ldr r0, =ahv_uart_unexpected_message
    ldr r4, =ahv_kernel_printf_target
    blx r4
2:  ldr r0, =ahv_uart_heartbeat_count
    ldr r2, [r0]
    adds r2, r2, #1
    cmp r2, #80               /* 80 x 250 ms = 20 seconds */
    blo 3f
    movs r2, #0
    str r2, [r0]
    ldr r0, =ahv_uart_registers
    ldr r0, [r0]
    ldr r1, [r0, #4]          /* IER must stay zero with uart0 disabled */
    ldr r0, =ahv_uart_gicd
    ldr r0, [r0]
    ldr r2, [r0, #0x104]
    ands r2, r2, #1
    ldr r0, =ahv_uart_remask_count
    ldr r3, [r0]
    ldr r0, =ahv_uart_heartbeat_message
    ldr r4, =ahv_kernel_printf_target
    blx r4
    b 4f
3:  str r2, [r0]
4:  pop {r4, pc}

.thumb_func
ahv_uart_reboot_feed:
    ldr r1, =ahv_uart_match_index
    ldr r2, [r1]
    ldr r3, =ahv_uart_reboot_token
    ldrb r3, [r3, r2]
    cmp r0, r3
    bne 1f
    adds r2, r2, #1
    ldr r3, =ahv_uart_reboot_token
    ldrb r3, [r3, r2]
    cbz r3, 2f
    str r2, [r1]
    movs r0, #0
    bx lr
1:  ldr r3, =ahv_uart_reboot_token
    ldrb r3, [r3]
    cmp r0, r3
    ite eq
    moveq r2, #1
    movne r2, #0
    str r2, [r1]
    movs r0, #0
    bx lr
2:  movs r2, #0
    str r2, [r1]
    movs r0, #1
    bx lr

/* Entered from the existing ARM-state NS IRQ callback after it has read
 * GICC_IAR into r4 and decoded INTID into r6. r1 is the mapped GICD base.
 * Its r4-r6/lr save remains on the stack; return exactly as that callback
 * would. Record the first unexpected ID for the thread-context UART log. */
.arm
.balign 4
.global ahv_uart_unexpected_irq_recover
ahv_uart_unexpected_irq_recover:
    cmp r6, #1020             /* 1020-1023 are special/spurious IDs */
    bhs 2f
    ldr r0, =ahv_unexpected_irq_id
    ldr r2, [r0]
    mvn r3, #0
    cmp r2, r3
    streq r6, [r0]
    cmp r6, #16               /* SGIs cannot be disabled here */
    blo 1f
    mov r0, r6, lsr #5
    add r0, r1, r0, lsl #2
    and r2, r6, #31
    mov r3, #1
    lsl r3, r3, r2
    str r3, [r0, #0x180]      /* GICD_ICENABLER for this INTID */
    dsb sy
1:  str r4, [r5, #0x10]      /* EOI the full IAR, including SGI source */
2:  pop {r4, r5, r6, pc}
.thumb
#endif

#ifdef AHV_HEADLESS_BACKLIGHT
.thumb_func
.global ahv_backlight_callback
ahv_backlight_callback:
    push {r3-r5, lr}
    /* Storage already owns a proven Device mapping of this PIO page. */
    movs r0, #0
    ldr r1, =0x01c20900         /* PH_CFG1: PH10 function at bits 11:8 */
    ldr r3, =ahv_board_read32_target
    blx r3
    mov r2, r0
    lsrs r2, r2, #8
    ands r2, r2, #15
    cmp r2, #1                   /* preserve bootloader's output mode */
    bne 5f
    movs r0, #0
    ldr r1, =0x01c2090c         /* PH_DATA: backlight enable is bit 10 */
    ldr r3, =ahv_board_read32_target
    blx r3
    mov r4, r0
    movs r5, #1
    lsls r5, r5, #10
    tst r4, r5
    beq 4f
    bic r2, r4, r5
    movs r0, #0
    ldr r1, =0x01c2090c
    ldr r3, =ahv_board_write32_target
    blx r3
    dsb sy
    movs r0, #0
    ldr r1, =0x01c2090c
    ldr r3, =ahv_board_read32_target
    blx r3
    tst r0, r5
    bne 5f
    ldr r0, =ahv_backlight_off_message
    b 6f
4:  ldr r0, =ahv_backlight_already_off_message
    b 6f
5:  ldr r0, =ahv_backlight_failed_message
6:  ldr r3, =ahv_print_string_target
    blx r3
#ifdef AHV_PMIC_PROBE
    /* Reuse the proven thread-context callback; no third thread call. */
    bl ahv_pmic_callback
#endif
    pop {r3-r5, pc}
#endif

#ifdef AHV_PMIC_PROBE
/* The read-only build never writes an AXP803 register. The optional current
 * policy may change only REG35[7:4], after chip ID and BC-source checks. */
.thumb_func
.global ahv_pmic_callback
ahv_pmic_callback:
    push {r4-r7, lr}
    sub sp, sp, #4
    /* The already-mapped WDOG0 resets to Jumpdrive if this experiment faults.
     * 0xb1 is the A64's 16-second whole-system watchdog interval. */
    ldr r1, =ahv_watchdog_va_target
    ldr r1, [r1]
    cmp r1, #0
    beq 16f
    str r1, [sp]
    movs r2, #1
    str.w r2, [r1, #0xb4]
    movs r2, #0xb1
    str.w r2, [r1, #0xb8]
    dsb sy
    ldr r0, =0x01f01000        /* R_PRCM page; fail closed if RSB gated */
    ldr r1, =0x1000
    ldr r3, =ahv_ml_io_map_target
    blx r3
    cmp r0, #0
    beq.w 9f
    mov r5, r0
    ldr r1, =0x01f01000
    ldr r2, =0x01f02000
    movs r3, #3
    ldr r7, =ahv_pmap_map_bd_target
    blx r7
    add.w r6, r5, #0x1000
    cmp r0, r6
    bne 9f
#if defined(AHV_GPIO_DUMP) || defined(AHV_PL9_INPUT)
    /* PD/PH use storage's proven PIO Device mapping. R_PIO needs its own
     * Device page; r5 still holds the separate R_PRCM mapping. */
    ldr r0, =0x01f02000
    ldr r1, =0x1000
    ldr r3, =ahv_ml_io_map_target
    blx r3
    cmp r0, #0
    beq.w 9f
    mov r6, r0
    ldr r1, =0x01f02000
    ldr r2, =0x01f03000
    movs r3, #3
    ldr r7, =ahv_pmap_map_bd_target
    blx r7
    add.w r2, r6, #0x1000
    cmp r0, r2
    bne 9f
#ifdef AHV_PL9_INPUT
    /* PL9 is an input-only DRVVBUS observation on the suspected v1.2a.
     * Never alter its data latch or select output mode. */
    add.w r4, r6, #0xc00        /* PL bank within mapped R_PIO page */
    ldr r7, [r4, #4]             /* PL_CFG1: PL9 function bits 7:4 */
    bic r2, r7, #0xf0           /* function 0 = GPIO input */
    str r2, [r4, #4]
    ldr r7, [r4, #0x20]         /* PL_PULL1: PL9 bits 3:2 */
    bic r2, r7, #0x0c          /* no pull */
    str r2, [r4, #0x20]
    dsb sy
    ldr r2, [r4, #4]
    tst r2, #0xf0
    bne 24f
    ldr r3, [r4, #0x20]
    tst r3, #0x0c
    bne 24f
    ldr r1, [r4, #0x10]         /* PL_DATA input sense, never written */
    ubfx r1, r1, #9, #1
    ldr r0, =ahv_pl9_input_message
    ldr r7, =ahv_kernel_printf_target
    blx r7
    b 25f
24: ldr r0, =ahv_pl9_failed_message
    ldr r7, =ahv_print_string_target
    blx r7
25:
#endif
#ifdef AHV_GPIO_DUMP
    ldr r7, =ahv_gpio_addresses
20: ldr r1, [r7]
    adds r7, r7, #4
    cbz r1, 21f
    ldr r3, =0x01f00000
    cmp r1, r3
    blo 22f
    ldr r3, =0x01f02000
    sub r2, r1, r3
    ldr r2, [r6, r2]
    b 23f
22: mov r4, r1
    movs r0, #0
    ldr r3, =ahv_board_read32_target
    blx r3
    mov r2, r0
    mov r1, r4
23: ldr r0, =ahv_gpio_value_message
    ldr r3, =ahv_kernel_printf_target
    blx r3
    b 20b
21:
#endif
#endif
    ldr r7, [r5, #0x428]      /* APB0 gate bit 3 = RSB */
    tst r7, #8
    beq 15f
    ldr r7, [r5, #0x4b0]      /* APB0 reset release bit 3 */
    tst r7, #8
    beq 15f
    ldr r0, =0x01f03000        /* RSB page, controller at +0x400 */
    ldr r1, =0x1000
    ldr r3, =ahv_ml_io_map_target
    blx r3
    cmp r0, #0
    beq.w 9f
    mov r4, r0
    ldr r1, =0x01f03000
    ldr r2, =0x01f04000
    movs r3, #3                /* proven physical Device descriptor */
    ldr r7, =ahv_pmap_map_bd_target
    blx r7
    add.w r5, r4, #0x1000
    cmp r0, r5
    bne 9f
    add.w r4, r4, #0x400
#ifdef AHV_PMIC_LIMIT
    ldr r3, =ahv_pmic_limit_attempted
    ldr r0, [r3]
    cmp r0, #0
    bne 18f
    movs r0, #1
    str r0, [r3]
    bl ahv_pmic_limit_once
    b 17f
18: bl ahv_pmic_check_fallback
17:
#endif
#ifdef AHV_PMIC_DUMP
    /* One bounded read-only snapshot: power/BC controls and GPIO/rail state. */
    movs r5, #0
17: mov r0, r5
    bl ahv_pmic_read_print
    adds r5, r5, #1
    cmp r5, #0x40
    blo 17b
    movs r5, #0x80
18: mov r0, r5
    bl ahv_pmic_read_print
    adds r5, r5, #1
    cmp r5, #0xa0
    blo 18b
#else
    movs r0, #3                /* AXP803 chip ID */
    bl ahv_pmic_read_print
    movs r0, #0                /* input power status */
    bl ahv_pmic_read_print
    movs r0, #1                /* charge state */
    bl ahv_pmic_read_print
    movs r0, #0x2c             /* BC detection state */
    bl ahv_pmic_read_print
    movs r0, #0x2e             /* USB speed/state */
    bl ahv_pmic_read_print
    movs r0, #0x2f             /* BC detection result */
    bl ahv_pmic_read_print
    movs r0, #0x30             /* VBUS path control */
    bl ahv_pmic_read_print
    movs r0, #0x33             /* charger enable/current setting */
    bl ahv_pmic_read_print
    movs r0, #0x35             /* VBUS current limit, bits 7:4 */
    bl ahv_pmic_read_print
#endif
 #ifdef AHV_PMIC_ADC
    movs r5, #0x56
19: mov r0, r5
    bl ahv_pmic_read_print
    adds r5, r5, #1
    cmp r5, #0x80
    blo 19b
#endif
    b 10f
15: ldr r0, =ahv_pmic_gated_message
    ldr r3, =ahv_print_string_target
    blx r3
    b 10f
9:  ldr r0, =ahv_pmic_mapping_failed_message
    ldr r3, =ahv_print_string_target
    blx r3
10: ldr r1, [sp]
    movs r2, #0
    str.w r2, [r1, #0xb8]      /* disarm before returning to normal XNU */
    dsb sy
    add sp, sp, #4
    pop {r4-r7, pc}
16: ldr r0, =ahv_pmic_watchdog_missing_message
    ldr r3, =ahv_print_string_target
    blx r3
    add sp, sp, #4
    pop {r4-r7, pc}

.thumb_func
ahv_pmic_read_print:
    push {r5-r7, lr}
    mov r5, r0
    ldr r7, [r4, #0x00]
    tst r7, #0x80             /* refuse to overlap an in-flight command */
    bne 13f
    ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]       /* clear stale W1C status */
    movs r7, #0x8b            /* RSB RD8 */
    str r7, [r4, #0x2c]
    ldr r7, =0x002d0000      /* AXP803 runtime address, no PMIC write */
    str r7, [r4, #0x30]
    str r5, [r4, #0x10]
    movs r7, #0x80
    str r7, [r4, #0x00]
    dsb sy
    ldr r6, =1000000
11: ldr r7, [r4, #0x00]
    tst r7, #0x80
    beq 12f
    subs r6, r6, #1
    bne 11b
    b 13f
12: ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]
    cmp r7, #1
    bne 13f
    ldr r7, [r4, #0x1c]
    uxtb r2, r7
    b 14f
13: mvn r2, #0               /* ffffffff denotes timeout/status error */
14: ldr r0, =ahv_pmic_value_message
    mov r1, r5
    ldr r3, =ahv_kernel_printf_target
    blx r3
    pop {r5-r7, pc}

#ifdef AHV_PMIC_LIMIT
/* r4 points at the Device-mapped RSB controller. Return byte or -1. */
.thumb_func
ahv_pmic_read8:
    push {r5-r7, lr}
    mov r5, r0
    ldr r7, [r4]
    tst r7, #0x80
    bne 3f
    ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]
    movs r7, #0x8b
    str r7, [r4, #0x2c]
    ldr r7, =0x002d0000
    str r7, [r4, #0x30]
    str r5, [r4, #0x10]
    movs r7, #0x80
    str r7, [r4]
    dsb sy
    ldr r6, =1000000
1:  ldr r7, [r4]
    tst r7, #0x80
    beq 2f
    subs r6, r6, #1
    bne 1b
    b 3f
2:  ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]
    cmp r7, #1
    bne 3f
    ldr r0, [r4, #0x1c]
    uxtb r0, r0
    pop {r5-r7, pc}
3:  mvn r0, #0
    pop {r5-r7, pc}

/* r0=register, r1=value. Return zero only after an acknowledged WR8. */
.thumb_func
ahv_pmic_write8:
    push {r5-r7, lr}
    mov r5, r0
    mov r6, r1
    ldr r7, [r4]
    tst r7, #0x80
    bne 3f
    ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]
    movs r7, #0x4e            /* A64 RSB WR8 */
    str r7, [r4, #0x2c]
    ldr r7, =0x002d0000
    str r7, [r4, #0x30]
    str r5, [r4, #0x10]
    str r6, [r4, #0x1c]
    movs r7, #0x80
    str r7, [r4]
    dsb sy
    ldr r6, =1000000
1:  ldr r7, [r4]
    tst r7, #0x80
    beq 2f
    subs r6, r6, #1
    bne 1b
    b 3f
2:  ldr r7, [r4, #0x0c]
    ands r7, r7, #7
    str r7, [r4, #0x0c]
    cmp r7, #1
    bne 3f
    movs r0, #0
    pop {r5-r7, pc}
3:  mvn r0, #0
    pop {r5-r7, pc}

/* The PMIC datasheet allows 1500 mA for CDP/DCP and 900 mA for a
 * SuperSpeed SDP. A plain SDP or unknown detection keeps its existing limit.
 * Only REG35[7:4] may change; the lower charger/temperature bits survive. */
.thumb_func
ahv_pmic_limit_once:
    push {r5-r7, lr}
    movs r0, #3
    bl ahv_pmic_read8
    cmp r0, #0x51
    bne 8f
    movs r0, #0x2c
    bl ahv_pmic_read8
    cmp r0, #0
    blt 8f
    tst r0, #4                /* BC detection still in progress */
    bne 8f
    movs r0, #0x2f
    bl ahv_pmic_read8
    cmp r0, #0
    blt 8f
    lsrs r0, r0, #5
    cmp r0, #2                /* CDP */
    beq 1f
    cmp r0, #3                /* DCP */
    beq 1f
    cmp r0, #1                /* SDP */
    bne 8f
    movs r0, #0x2e
    bl ahv_pmic_read8
    cmp r0, #0
    blt 8f
    tst r0, #0x10            /* PMIC's USB SuperSpeed indication */
    beq 7f
    movs r6, #2              /* 900 mA */
    b 2f
1:  movs r6, #3              /* 1500 mA */
2:  movs r0, #0x35
    bl ahv_pmic_read8
    cmp r0, #0
    blt 8f
    mov r5, r0
    lsrs r7, r5, #4
    cmp r7, r6
    beq 6f
    ands r5, r5, #15
    lsls r7, r6, #4
    orrs r5, r5, r7
3:  movs r0, #0x35
    mov r1, r5
    bl ahv_pmic_write8
    cmp r0, #0
    bne 4f
    movs r0, #0x35
    bl ahv_pmic_read8
    cmp r0, r5
    beq 6f
4:  cmp r6, #3
    bne 8f
    movs r6, #2              /* WR8/readback failure: fallback 900 mA */
    movs r5, #0x35
    bl ahv_pmic_read8
    cmp r0, #0
    blt 8f
    ands r0, r0, #15
    mov r5, r0
    movs r7, #0x20
    orrs r5, r5, r7
    movs r0, #0x35
    mov r1, r5
    bl ahv_pmic_write8
    cmp r0, #0
    bne 8f
    movs r0, #0x35
    bl ahv_pmic_read8
    cmp r0, r5
    bne 8f
6:  ldr r3, =ahv_pmic_limit_selected
    str r6, [r3]
    cmp r6, #3
    bne 9f
    ldr r0, =ahv_pmic_1500_message
    b 10f
9:  ldr r0, =ahv_pmic_900_message
    b 10f
7:  ldr r0, =ahv_pmic_sdp_message
    b 10f
8:  ldr r0, =ahv_pmic_unsafe_message
10: ldr r3, =ahv_print_string_target
    blx r3
    pop {r5-r7, pc}

/* A later sample may reject the 1500 mA trial if VBUS is unusable or the
 * charger is still idle. Never increase the input limit on a failing path. */
.thumb_func
ahv_pmic_check_fallback:
    push {r5-r7, lr}
    ldr r7, =ahv_pmic_limit_selected
    ldr r0, [r7]
    cmp r0, #3
    bne 3f
    movs r0, #0
    bl ahv_pmic_read8
    cmp r0, #0
    blt 1f
    tst r0, #0x10            /* usable VBUS */
    beq 1f
    movs r0, #1
    bl ahv_pmic_read8
    cmp r0, #0
    blt 1f
    tst r0, #0x40            /* actively charging */
    bne 3f
1:  movs r0, #0x35
    bl ahv_pmic_read8
    cmp r0, #0
    blt 3f
    ands r0, r0, #15
    mov r5, r0
    movs r6, #0x20
    orrs r5, r5, r6
    movs r0, #0x35
    mov r1, r5
    bl ahv_pmic_write8
    cmp r0, #0
    bne 3f
    movs r0, #0x35
    bl ahv_pmic_read8
    cmp r0, r5
    bne 3f
    movs r0, #2
    str r0, [r7]
    ldr r0, =ahv_pmic_fallback_message
    ldr r3, =ahv_print_string_target
    blx r3
3:  pop {r5-r7, pc}
#endif
#endif

.section .rodata, "a", %progbits
ahv_reboot_message: .asciz "AppleHV: clean reboot thread call fired\n"
ahv_reboot_returned_message: .asciz "AppleHV: BSD boot returned unexpectedly\n"
#ifdef AHV_UART_REBOOT
ahv_uart_irq_message: .asciz "AppleHV UART: spi32_before=%08x after=%08x ier=%08x\n"
ahv_uart_unexpected_message: .asciz "AppleHV UART: unexpected IRQ id=%u masked/EOI\n"
ahv_uart_heartbeat_message: .asciz "AppleHV UART heartbeat: ier=%08x spi32=%u remask=%u\n"
ahv_uart_ready_message: .asciz "AppleHV: UART clean-reboot listener ready\n"
ahv_uart_failed_message: .asciz "AppleHV: UART listener failed, timed reboot retained\n"
ahv_uart_accepted_message: .asciz "AppleHV: UART reboot command accepted\n"
ahv_uart_reboot_token: .asciz "!AHVRB-4A102!"
#endif
#ifdef AHV_ANX_OFF
ahv_anx_off_ok_message: .asciz "AppleHV ANX7688: defined OFF pins verified PD10=1 PD6/9/11=0\n"
ahv_anx_off_fail_message: .asciz "AppleHV ANX7688: OFF pin readback FAILED\n"
#endif
#ifdef AHV_HEADLESS_BACKLIGHT
ahv_backlight_off_message: .asciz "AppleHV: headless backlight off PH10\n"
ahv_backlight_already_off_message: .asciz "AppleHV: headless backlight already off\n"
ahv_backlight_failed_message: .asciz "AppleHV: headless backlight PH10 unavailable\n"
ahv_backlight_schedule_failed_message: .asciz "AppleHV: headless backlight schedule failed\n"
#endif
#ifdef AHV_PMIC_PROBE
ahv_pmic_mapping_failed_message: .asciz "AppleHV PMIC: Device map failed\n"
ahv_pmic_gated_message: .asciz "AppleHV PMIC: RSB gated, skipped\n"
ahv_pmic_watchdog_missing_message: .asciz "AppleHV PMIC: watchdog map unavailable, skipped\n"
ahv_pmic_value_message: .asciz "AppleHV PMIC: reg=%02x value=%08x\n"
#ifdef AHV_GPIO_DUMP
ahv_gpio_value_message: .asciz "AppleHV GPIO: addr=%08x value=%08x\n"
.balign 4
ahv_gpio_addresses:
    .word 0x01c2086c, 0x01c20870, 0x01c20874, 0x01c20878, 0x01c2087c
    .word 0x01c208fc, 0x01c20900, 0x01c20904, 0x01c20908, 0x01c2090c
    .word 0x01f02c00, 0x01f02c04, 0x01f02c08, 0x01f02c0c, 0x01f02c10
    .word 0
#endif
#ifdef AHV_PL9_INPUT
ahv_pl9_input_message: .asciz "AppleHV PL9: input=%u cfg=%08x pull=%08x\n"
ahv_pl9_failed_message: .asciz "AppleHV PL9: input/no-pull readback FAILED\n"
#endif
#ifdef AHV_PMIC_SCHEDULE
ahv_pmic_schedule_failed_message: .asciz "AppleHV PMIC: probe schedule failed\n"
#endif
#ifdef AHV_PMIC_LIMIT
ahv_pmic_1500_message: .asciz "AppleHV PMIC: VBUS limit 1500mA readback OK\n"
ahv_pmic_900_message: .asciz "AppleHV PMIC: VBUS limit 900mA readback OK\n"
ahv_pmic_sdp_message: .asciz "AppleHV PMIC: USB2 SDP, retaining input limit\n"
ahv_pmic_unsafe_message: .asciz "AppleHV PMIC: source/RSB uncertain, limit unchanged\n"
ahv_pmic_fallback_message: .asciz "AppleHV PMIC: no charge at 1500mA; fallback 900mA readback OK\n"
#endif
#endif

.section .data, "aw", %progbits
.balign 8
.global ahv_reboot_deadline
ahv_reboot_deadline: .word 0, 0
.global ahv_reboot_status
ahv_reboot_status: .word 0
#ifdef AHV_UART_REBOOT
.balign 8
ahv_uart_poll_deadline: .word 0, 0
ahv_uart_registers: .word 0
ahv_uart_gicd: .word 0
ahv_uart_poll_call: .word 0
ahv_uart_match_index: .word 0
ahv_uart_heartbeat_count: .word 0
ahv_uart_remask_count: .word 0
ahv_unexpected_irq_id: .word 0xffffffff
ahv_unexpected_irq_logged: .word 0
#endif
#ifdef AHV_HEADLESS_BACKLIGHT
.balign 8
.global ahv_backlight_deadline
ahv_backlight_deadline: .word 0, 0
#endif
#ifdef AHV_PMIC_SCHEDULE
.balign 8
ahv_pmic_early_deadline: .word 0, 0
ahv_pmic_monitor_deadline: .word 0, 0
#endif
#ifdef AHV_PMIC_LIMIT
ahv_pmic_limit_attempted: .word 0
ahv_pmic_limit_selected: .word 0
#endif
.global ahv_timed_reboot_end
ahv_timed_reboot_end:
