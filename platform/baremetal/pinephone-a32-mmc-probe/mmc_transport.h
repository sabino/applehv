/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_A64_MMC_TRANSPORT_H
#define APPLEHV_A64_MMC_TRANSPORT_H

#include <stdint.h>
#include <stddef.h>

#define A64_MMC_BLOCK_BYTES 512u

typedef struct {
    uintptr_t base;
    uint32_t rca;
    uint32_t failed_command;
    uint32_t command_status;
    uint32_t capacity_blocks;
} A64MmcTransport;

/* Decode modeled CSD-v1 RESP0..3; zero rejects unsupported capacity/format. */
uint32_t a64_mmc_sdsc_blocks(const uint32_t response[4]);
int a64_mmc_init_sdsc(A64MmcTransport *host, uintptr_t base);
void a64_mmc_enable_command_irq(const A64MmcTransport *host);
void a64_mmc_start_read(const A64MmcTransport *host, uint32_t byte_offset);
void a64_mmc_start_write(const A64MmcTransport *host, uint32_t byte_offset);
uint32_t a64_mmc_command_status(const A64MmcTransport *host);
uint32_t a64_mmc_read_sector(const A64MmcTransport *host, uint32_t words[128]);
uint32_t a64_mmc_write_sector(const A64MmcTransport *host,
                             const uint32_t words[128]);

#endif
