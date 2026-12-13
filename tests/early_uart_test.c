/* SPDX-License-Identifier: MIT */
#include "early_uart.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>

static uint32_t registers[8];
static unsigned map_calls;
static uintptr_t mapped;
static uintptr_t io_map(uintptr_t address, uintptr_t size)
{
    assert(address == 0x01c28000u && size == 0x1000u);
    ++map_calls;
    return mapped;
}

int main(void)
{
    AhvEarlyUart uart = {0};
    assert(!ahv_early_uart_init(NULL, io_map));
    assert(!ahv_early_uart_init(&uart, NULL));
    assert(!ahv_early_uart_init(&uart, io_map));
    mapped = (uintptr_t)registers + 1;
    assert(!ahv_early_uart_init(&uart, io_map));
    assert(!uart.registers);
    assert(ahv_early_uart_getc(&uart) == -1);
    assert(!ahv_early_uart_putc(&uart, 42, 5));
    mapped = (uintptr_t)registers;
    assert(ahv_early_uart_init(&uart, io_map));
    unsigned before = map_calls;
    assert(ahv_early_uart_init(&uart, io_map) && map_calls == before);
    registers[0] = 0xdeadbeefu;
    assert(!ahv_early_uart_putc(&uart, 42, 5));
    assert(registers[0] == 0xdeadbeefu && uart.transmit_timeouts == 1);
    registers[5] = 0x20;
    assert(!ahv_early_uart_putc(&uart, 42, 0));
    assert(registers[0] == 0xdeadbeefu);
    assert(ahv_early_uart_putc(&uart, 0xe5, 1));
    assert(registers[0] == 0xe5 && registers[5] == 0x20);
    assert(ahv_early_uart_getc(&uart) == -1);
    registers[5] |= 1;
    registers[0] = 0x1ff;
    assert(ahv_early_uart_getc(&uart) == 255);
    registers[5] = 0;
    uart.transmit_timeouts = UINT32_MAX;
    assert(!ahv_early_uart_putc(&uart, 1, 1));
    assert(uart.transmit_timeouts == UINT32_MAX);
    puts("early_uart_test: PASS");
    return 0;
}
