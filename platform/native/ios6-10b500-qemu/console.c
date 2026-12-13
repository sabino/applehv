/* SPDX-License-Identifier: MIT
 * Original UART adapter, confined to the exact 10B500 QEMU experiment.
 * The underlying A64 UART implementation is shared with accepted profiles.
 */
#include <stdint.h>
#include "early_uart.h"

extern uintptr_t xnu_io_map(uintptr_t, uintptr_t);
AhvEarlyUart ios6_uart;

int ios6_serial_init(void)
{
    return ahv_early_uart_init(&ios6_uart, xnu_io_map);
}

void ios6_serial_putc(int character)
{
    if (!ios6_serial_init()) return;
    (void)ahv_early_uart_putc(&ios6_uart, (uint8_t)character, 1000000);
}

int ios6_serial_getc(void)
{
    if (!ios6_serial_init()) return -1;
    return ahv_early_uart_getc(&ios6_uart);
}

void ios6_console_putc(uint32_t unit, uint32_t line, int character)
{
    (void)unit; (void)line;
    ios6_serial_putc(character);
}
