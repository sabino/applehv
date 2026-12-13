/* SPDX-License-Identifier: MIT
 * Minimal A64 MMC0 PIO transport for a synthetic, byte-addressed SD card.
 * Caller owns interrupt-controller setup and delivery.
 */
#include "mmc_transport.h"

static uint32_t read32(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static void write32(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

static uint32_t send_command(A64MmcTransport *host, uint32_t command,
                             uint32_t argument, uint32_t flags)
{
    write32(host->base + 0x38, 0xffffffffu);
    write32(host->base + 0x1c, argument);
    write32(host->base + 0x18, 0x80000000u | flags | command);
    for (unsigned i = 0; i < 1000000; i++) {
        uint32_t status = read32(host->base + 0x38);
        if (status & 0x6u) {
            return status;
        }
    }
    return 0;
}

static int command_ok(A64MmcTransport *host, uint32_t command,
                      uint32_t argument, uint32_t flags)
{
    host->command_status = send_command(host, command, argument, flags);
    if ((host->command_status & 0x6u) == 0x4u) {
        return 1;
    }
    host->failed_command = command;
    return 0;
}

uint32_t a64_mmc_sdsc_blocks(const uint32_t response[4])
{
    if (!response || (response[3] >> 30) != 0) return 0;
    unsigned read_bits = (response[2] >> 16) & 15u;
    if (read_bits < 9 || read_bits > 11) return 0;
    uint32_t size = ((response[2] & 0x3ffu) << 2) | (response[1] >> 30);
    unsigned multiplier = (response[1] >> 15) & 7u;
    uint64_t bytes = (uint64_t)(size + 1u) << (read_bits + multiplier + 2u);
    /* This diagnostic supports byte-addressed cards up to 1 GiB only. */
    if (bytes > (1u << 30)) return 0;
    return (uint32_t)(bytes >> 9);
}

int a64_mmc_init_sdsc(A64MmcTransport *host, uintptr_t base)
{
    host->base = base;
    host->rca = 0;
    host->failed_command = 0xffffffffu;
    host->command_status = 0;
    host->capacity_blocks = 0;
    if (!(read32(base + 0x3c) & 0x100u)) {
        return 0;
    }
    write32(base + 0x30, 0);
    write32(base, 0x10u);
    if (!command_ok(host, 0, 0, 0) ||
        !command_ok(host, 8, 0x1aau, 0x40u) ||
        (read32(base + 0x20) & 0xfffu) != 0x1aau ||
        !command_ok(host, 55, 0, 0x40u) ||
        !command_ok(host, 41, 0x00ff8000u, 0x40u) ||
        (read32(base + 0x20) & 0xc0000000u) != 0x80000000u ||
        !command_ok(host, 2, 0, 0xc0u) ||
        !command_ok(host, 3, 0, 0x40u)) {
        return 0;
    }
    host->rca = read32(base + 0x20) & 0xffff0000u;
    if (!host->rca || !command_ok(host, 9, host->rca, 0xc0u)) return 0;
    uint32_t response[4];
    for (unsigned i = 0; i < 4; i++) response[i] = read32(base + 0x20 + i * 4);
    host->capacity_blocks = a64_mmc_sdsc_blocks(response);
    if (!host->capacity_blocks) return 0;
    if (!host->rca ||
        !command_ok(host, 7, host->rca, 0x40u) ||
        !command_ok(host, 16, A64_MMC_BLOCK_BYTES, 0x40u)) {
        return 0;
    }
    return 1;
}

void a64_mmc_enable_command_irq(const A64MmcTransport *host)
{
    write32(host->base + 0x38, 0xffffffffu);
    write32(host->base + 0x30, 0x4u);
}

void a64_mmc_start_read(const A64MmcTransport *host, uint32_t byte_offset)
{
    write32(host->base + 0x38, 0xffffffffu);
    write32(host->base + 0x10, A64_MMC_BLOCK_BYTES);
    write32(host->base + 0x14, A64_MMC_BLOCK_BYTES);
    write32(host->base + 0x1c, byte_offset);
    write32(host->base + 0x18, 0x80000251u); /* CMD17, response, read data. */
}

void a64_mmc_start_write(const A64MmcTransport *host, uint32_t byte_offset)
{
    write32(host->base + 0x38, 0xffffffffu);
    write32(host->base + 0x10, A64_MMC_BLOCK_BYTES);
    write32(host->base + 0x14, A64_MMC_BLOCK_BYTES);
    write32(host->base + 0x1c, byte_offset);
    write32(host->base + 0x18, 0x80000658u); /* CMD24, response, write data. */
}

uint32_t a64_mmc_command_status(const A64MmcTransport *host)
{
    return read32(host->base + 0x38);
}

uint32_t a64_mmc_read_sector(const A64MmcTransport *host, uint32_t words[128])
{
    for (unsigned i = 0; i < A64_MMC_BLOCK_BYTES / 4; i++) {
        words[i] = read32(host->base + 0x200);
    }
    uint32_t status = read32(host->base + 0x38);
    write32(host->base + 0x38, status);
    return status;
}

uint32_t a64_mmc_write_sector(const A64MmcTransport *host,
                             const uint32_t words[128])
{
    for (unsigned i = 0; i < A64_MMC_BLOCK_BYTES / 4; i++) {
        write32(host->base + 0x200, words[i]);
    }
    uint32_t status = read32(host->base + 0x38);
    write32(host->base + 0x38, status);
    return status;
}
