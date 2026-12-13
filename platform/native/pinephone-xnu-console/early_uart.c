/* SPDX-License-Identifier: MIT
 * A64 UART0: register shift 2 and I/O width 4, per the Linux A64 DTS.
 * 16550 LSR bit 5 is THRE; bit 0 is data ready. No Samsung register contract.
 */
#include "early_uart.h"

int ahv_early_uart_init(AhvEarlyUart *uart, AhvEarlyIoMap map)
{
    if (!uart || !map) return 0;
    if (uart->registers) return 1;
    uintptr_t base = map(0x01c28000u, 0x1000u);
    if (!base || (base & 3u)) return 0;
    uart->registers = (volatile uint32_t *)base;
    return 1;
}

int ahv_early_uart_putc(AhvEarlyUart *uart, uint8_t byte, uint32_t max_polls)
{
    if (!uart || !uart->registers || !max_polls) return 0;
    for (uint32_t poll = 0; poll < max_polls; ++poll) {
        if (uart->registers[5] & 0x20u) {
            uart->registers[0] = byte;
            return 1;
        }
    }
    if (uart->transmit_timeouts != UINT32_MAX) ++uart->transmit_timeouts;
    return 0;
}

int ahv_early_uart_getc(AhvEarlyUart *uart)
{
    if (!uart || !uart->registers || !(uart->registers[5] & 1u)) return -1;
    return (int)(uart->registers[0] & 0xffu);
}
