/* SPDX-License-Identifier: MIT
 * Synthetic QEMU MMC2/eMMC read-only guest diagnostic. No physical target.
 */
#include <stdint.h>
#include "emmc_board.h"
#include "emmc_transport.h"

#define UART0 0x01c28000u
#define LBA 17u
#define EXPECTED_SECTORS (3u * 1024u * 1024u * 1024u / 512u)

static uint32_t mmio_read(void *context, uint32_t address)
{
    (void)context;
    return *(volatile uint32_t *)(uintptr_t)address;
}

static void mmio_write(void *context, uint32_t address, uint32_t value)
{
    (void)context;
    *(volatile uint32_t *)(uintptr_t)address = value;
}

static uint64_t physical_counter(void)
{
    uint32_t low, high;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(low), "=r"(high));
    return ((uint64_t)high << 32) | low;
}

static void delay_us(void *context, uint32_t microseconds)
{
    (void)context;
    uint32_t frequency;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(frequency));
    if (!frequency) return;
    /* Round upward to a whole counter tick per microsecond, so a board
     * delay never undershoots the requested duration. */
    uint32_t ticks_per_us = frequency / 1000000u +
                            (frequency % 1000000u != 0);
    uint64_t ticks = (uint64_t)ticks_per_us * microseconds;
    uint64_t start = physical_counter();
    while (physical_counter() - start < ticks) {
    }
}

static int power_ready(void *context)
{
    (void)context;
    /* The QTest machine's synthetic eMMC does not model AXP803 rails. */
    return 1;
}

static uint32_t controller_read(void *context, uint32_t offset)
{
    return mmio_read(context, AHV_EMMC_MMC2_PHYSICAL_BASE + offset);
}

static void controller_write(void *context, uint32_t offset, uint32_t value)
{
    mmio_write(context, AHV_EMMC_MMC2_PHYSICAL_BASE + offset, value);
}

static void putc_uart(char value)
{
    for (uint32_t poll = 0; poll < 1000000u; poll++) {
        if (mmio_read(0, UART0 + 0x14) & 0x20u) {
            *(volatile uint8_t *)(uintptr_t)UART0 = value;
            return;
        }
    }
}

static void puts_uart(const char *message)
{
    while (*message) putc_uart(*message++);
}

static void fail(const char *stage)
{
    puts_uart("A32_EMMC_FAIL_");
    puts_uart(stage);
    putc_uart('\n');
}

void probe_main(void)
{
    uint8_t sector[512];
    AhvEmmcBoardState board;
    AhvEmmcBoardIo board_io = {
        0, mmio_read, mmio_write, delay_us, power_ready, 1, 200000
    };
    AhvEmmcIo card_io = {
        0, controller_read, controller_write, delay_us, 100000
    };
    AhvEmmcCard card;

    puts_uart("A32_EMMC_ENTER\n");
    uint32_t frequency;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(frequency));
    if (!frequency) {
        fail("TIMER");
        return;
    }
    if (ahv_emmc_board_prepare(&board, board_io) != AHV_EMMC_BOARD_OK ||
        !board.prepared) {
        fail("BOARD");
        return;
    }
    puts_uart("A32_EMMC_BOARD_READY\n");
    if (ahv_emmc_init_read_only(&card, card_io) != AHV_EMMC_OK ||
        !card.ready || card.sectors != EXPECTED_SECTORS ||
        card.ext_csd_revision != 8 || (card.partition_config & 7u)) {
        fail("CARD");
        return;
    }
    puts_uart("A32_EMMC_CARD_READY\n");
    if (ahv_emmc_read_user_sector(&card, LBA, sector) != AHV_EMMC_OK) {
        fail("READ");
        return;
    }
    for (uint32_t index = 0; index < 512; index++) {
        if (sector[index] != (uint8_t)((index ^ 0x5au) & 0xffu)) {
            fail("DATA");
            return;
        }
    }
    puts_uart("A32_EMMC_READ_PASS\n");
}
