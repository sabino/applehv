/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_EARLY_UART_H
#define APPLEHV_EARLY_UART_H
#include <stdint.h>

typedef uintptr_t (*AhvEarlyIoMap)(uintptr_t physical, uintptr_t bytes);
typedef struct {
    volatile uint32_t *registers;
    uint32_t transmit_timeouts;
} AhvEarlyUart;

/* Zero-initialize the state before first use. Single caller, existing UART0
 * clock/pin/baud setup, Device memory mapping.
 * These functions do not initialize clocks or change the UART baud rate.
 * The mapper is supplied by the exact kernel binding, never a fixed guest VA.
 */
int ahv_early_uart_init(AhvEarlyUart *uart, AhvEarlyIoMap map);
int ahv_early_uart_putc(AhvEarlyUart *uart, uint8_t byte, uint32_t max_polls);
int ahv_early_uart_getc(AhvEarlyUart *uart);
#endif
