/* SPDX-License-Identifier: MIT
 * Original AArch32 A64-MMC0 guest diagnostic; synthetic QEMU card only.
 */
#include <stdint.h>
#include <stddef.h>
#include "mmc_transport.h"

#define UART0 0x01c28000u
#define UART_ALIAS 0xf1c28000u
#define MMC_ALIAS 0xf1c0f000u
#define GICD_ALIAS 0xf1c81000u
#define GICC_ALIAS 0xf1c82000u
#define TABLE_BASE 0x40400000u
#define MMIO_DESCRIPTOR 0x01c10416u
#define MMC_IRQ_ID 92u
#define CARD_LAST_LBA 131071u
#define DATA_SECTOR_OFFSET 0x100000u
#define GPT_HEADER_OFFSET 0x200u
#define GPT_ENTRY_OFFSET 0x400u
#define WRITE_SECTOR_OFFSET 0x400000u

#if defined(MMC_WRITE_PROBE) && defined(MMC_VERIFY_ONLY)
#error Select one MMC persistence diagnostic mode
#endif

static uintptr_t uart_base = UART0;
static A64MmcTransport mmc;
static volatile uint32_t phase = 0xffffffffu;

static uint32_t read32(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static void write32(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

static void putc_uart(char c)
{
    for (unsigned i = 0; i < 1000000 &&
         !(read32(uart_base + 0x14) & 0x20); i++) {
    }
    *(volatile uint8_t *)uart_base = (uint8_t)c;
}

static void puts_uart(const char *s)
{
    while (*s) {
        putc_uart(*s++);
    }
}

static void hex32(uint32_t value)
{
    static const char digits[] = "0123456789abcdef";
    puts_uart("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        putc_uart(digits[(value >> shift) & 15]);
    }
}

static void field(const char *name, uint32_t value)
{
    puts_uart(name);
    putc_uart('=');
    hex32(value);
    putc_uart('\n');
}

static uint32_t enable_mmu(void)
{
    volatile uint32_t *table = (volatile uint32_t *)(uintptr_t)TABLE_BASE;
    for (unsigned i = 0; i < 4096; i++) {
        table[i] = 0;
    }
    for (unsigned i = 0; i < 128; i++) {
        table[0x400 + i] = (0x40000000u + (i << 20)) | 0x1402u;
    }
    table[0xf1c] = MMIO_DESCRIPTOR;
    uint32_t zero = 0, domain = 1, control;
    __asm__ volatile("dsb sy\n"
                     "mcr p15, 0, %0, c2, c0, 0\n"
                     "mcr p15, 0, %1, c2, c0, 2\n"
                     "mcr p15, 0, %2, c3, c0, 0\n"
                     "mcr p15, 0, %1, c8, c7, 0\n"
                     "dsb sy\n isb" :: "r"(TABLE_BASE), "r"(zero),
                     "r"(domain) : "memory");
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(control));
    control = (control & ~0x72083007u) | 1u;
    __asm__ volatile("mcr p15, 0, %0, c1, c0, 0\n isb" ::
                     "r"(control) : "memory");
    uart_base = UART_ALIAS;
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(control));
    return control;
}

#if !defined(MMC_VERIFY_ONLY)
static uint32_t crc32_header(const uint32_t words[128])
{
    const uint8_t *bytes = (const uint8_t *)words;
    uint32_t crc = 0xffffffffu;
    for (unsigned i = 0; i < 92; i++) {
        crc ^= (i >= 16 && i < 20) ? 0 : bytes[i];
        for (unsigned bit = 0; bit < 8; bit++) {
            crc = (crc >> 1) ^ ((crc & 1u) ? 0xedb88320u : 0);
        }
    }
    return ~crc;
}

static int verify_data_sector(const uint32_t words[128])
{
    uint32_t mismatches = 0;
    for (unsigned i = 0; i < A64_MMC_BLOCK_BYTES / 4; i++) {
        uint32_t offset = (i * 4u) & 0xffu;
        uint32_t expected = offset | ((offset + 1u) << 8) |
                            ((offset + 2u) << 16) | ((offset + 3u) << 24);
        if (words[i] != expected) {
            mismatches++;
        }
    }
    field("MMC0_FIRST", words[0]);
    field("MMC0_LAST", words[127]);
    field("MMC0_MISMATCH_WORDS", mismatches);
    return mismatches == 0;
}

static int verify_gpt_header(const uint32_t words[128])
{
    uint32_t computed = crc32_header(words);
    field("GPT_HEADER_CRC", words[4]);
    field("GPT_COMPUTED_CRC", computed);
    int valid = words[0] == 0x20494645u && words[1] == 0x54524150u &&
                words[2] == 0x00010000u && words[3] == 92u &&
                words[4] == computed && words[5] == 0 &&
                words[6] == 1 && words[7] == 0 &&
                words[8] == CARD_LAST_LBA && words[9] == 0 &&
                words[10] == 34 && words[11] == 0 &&
                words[12] == CARD_LAST_LBA - 33u && words[13] == 0 &&
                words[18] == 2 && words[19] == 0 &&
                words[20] == 128 && words[21] == 128;
    field("GPT_HEADER_VALID", valid ? 1u : 0u);
    return valid;
}

static int verify_gpt_entry(const uint32_t words[128])
{
    int valid = 1;
    for (unsigned i = 0; i < 4; i++) {
        valid &= words[i] == 0x11111111u && words[i + 4] == 0x22222222u;
    }
    valid &= words[8] == 2048u && words[9] == 0 &&
             words[10] == 4095u && words[11] == 0;
    field("GPT_ENTRY_FIRST_LBA", words[8]);
    field("GPT_ENTRY_LAST_LBA", words[10]);
    field("GPT_ENTRY_VALID", valid ? 1u : 0u);
    return valid;
}
#endif

#if defined(MMC_WRITE_PROBE) || defined(MMC_VERIFY_ONLY)
static uint32_t write_pattern(unsigned index)
{
    return 0x5a00cafeu ^ (index * 0x01010101u);
}

static int verify_written_sector(const uint32_t words[128])
{
    uint32_t mismatches = 0;
    for (unsigned i = 0; i < A64_MMC_BLOCK_BYTES / 4; i++) {
        mismatches += words[i] != write_pattern(i);
    }
    field("MMC0_WRITTEN_FIRST", words[0]);
    field("MMC0_WRITTEN_LAST", words[127]);
    field("MMC0_WRITTEN_MISMATCH_WORDS", mismatches);
    return mismatches == 0;
}
#endif

void probe_main(const void *fdt)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
#if defined(MMC_WRITE_PROBE)
    puts_uart("APPLEHV_PINEPHONE_A32_MMC0_WRITE_PROBE v1\n");
#elif defined(MMC_VERIFY_ONLY)
    puts_uart("APPLEHV_PINEPHONE_A32_MMC0_VERIFY_PROBE v1\n");
#else
    puts_uart("APPLEHV_PINEPHONE_A32_MMC0_PROBE v2\n");
#endif
    field("CPSR", cpsr);
    field("FDT", (uintptr_t)fdt);
    if ((cpsr & 0x1ffu) != 0x1d3u) {
        puts_uart("MMC0_FAIL_MODE\n");
        return;
    }
    uint32_t sctlr = enable_mmu();
    field("MMU_SCTLR", sctlr);
    uint32_t card_status = read32(MMC_ALIAS + 0x3c);
    field("MMC0_STATUS", card_status);
    if (!(sctlr & 1u) || !(card_status & 0x100u)) {
        puts_uart("MMC0_FAIL_MAPPING_OR_CARD\n");
        return;
    }
    if (!a64_mmc_init_sdsc(&mmc, MMC_ALIAS)) {
        field("MMC0_FAILED_CMD", mmc.failed_command);
        field("MMC0_FAILED_STATUS", mmc.command_status);
        puts_uart("MMC0_FAIL_INIT\n");
        return;
    }
    field("MMC0_RCA", mmc.rca);

    write32(GICD_ALIAS, 0);
    write32(GICC_ALIAS, 0);
    write32(GICD_ALIAS + 0x108, 1u << (MMC_IRQ_ID - 64u));
    write32(GICC_ALIAS + 4, 0xffu);
    write32(GICC_ALIAS, 1u);
    write32(GICD_ALIAS, 1u);
    a64_mmc_enable_command_irq(&mmc);
    phase = 0;
    __asm__ volatile("dsb sy\n cpsie i\n isb" ::: "memory");
#if defined(MMC_VERIFY_ONLY)
    a64_mmc_start_read(&mmc, WRITE_SECTOR_OFFSET);
#else
    a64_mmc_start_read(&mmc, DATA_SECTOR_OFFSET);
#endif
    for (;;) {
        __asm__ volatile("wfe");
    }
}

void irq_main(void)
{
    uint32_t id = read32(GICC_ALIAS + 0x00c) & 0x3ffu;
    uint32_t command_status = a64_mmc_command_status(&mmc);
    field("MMC0_IRQ_ID", id);
    field("MMC0_COMMAND_STATUS", command_status);
    if (id != MMC_IRQ_ID || !(command_status & 0x4u) ||
#if defined(MMC_WRITE_PROBE)
        (command_status & 0x2u) || phase > 4) {
#elif defined(MMC_VERIFY_ONLY)
        (command_status & 0x2u) || phase > 0) {
#else
        (command_status & 0x2u) || phase > 2) {
#endif
        puts_uart("MMC0_FAIL_IRQ_OR_COMMAND\n");
        return;
    }

#if defined(MMC_WRITE_PROBE)
    if (phase == 3) {
        uint32_t pattern[128];
        for (unsigned i = 0; i < A64_MMC_BLOCK_BYTES / 4; i++) {
            pattern[i] = write_pattern(i);
        }
        uint32_t status = a64_mmc_write_sector(&mmc, pattern);
        write32(GICC_ALIAS + 0x010, id);
        field("MMC0_WRITE_STATUS", status);
        if (!(status & 0x8u)) {
            puts_uart("MMC0_FAIL_WRITE_STATUS\n");
            phase = 5;
            return;
        }
        phase = 4;
        a64_mmc_start_read(&mmc, WRITE_SECTOR_OFFSET);
        return;
    }
#endif

    uint32_t words[128];
    uint32_t data_status = a64_mmc_read_sector(&mmc, words);
    write32(GICC_ALIAS + 0x010, id);
    field("MMC0_DATA_STATUS", data_status);
    if (!(data_status & 0x8u)) {
        puts_uart("MMC0_FAIL_DATA_STATUS\n");
        phase = 3;
        return;
    }
#if defined(MMC_VERIFY_ONLY)
    phase = 1;
    if (verify_written_sector(words)) {
        puts_uart("MMC0_PERSISTED_PASS\n");
    } else {
        puts_uart("MMC0_FAIL_PERSISTED\n");
    }
    return;
#else
#if defined(MMC_WRITE_PROBE)
    if (phase == 4) {
        phase = 5;
        if (verify_written_sector(words)) {
            puts_uart("MMC0_WRITE_READ_PASS\n");
        } else {
            puts_uart("MMC0_FAIL_WRITE_READ\n");
        }
        return;
    }
#endif
    if (phase == 0) {
        if (!verify_data_sector(words)) {
            puts_uart("MMC0_FAIL_DATA\n");
            phase = 3;
            return;
        }
        puts_uart("MMC0_SECTOR_PASS\n");
        phase = 1;
        a64_mmc_start_read(&mmc, GPT_HEADER_OFFSET);
    } else if (phase == 1) {
        if (!verify_gpt_header(words)) {
            puts_uart("MMC0_FAIL_GPT_HEADER\n");
            phase = 3;
            return;
        }
        phase = 2;
        a64_mmc_start_read(&mmc, GPT_ENTRY_OFFSET);
    } else {
        if (!verify_gpt_entry(words)) {
            puts_uart("MMC0_FAIL_GPT_ENTRY\n");
            phase = 3;
            return;
        }
        puts_uart("A32_MMC0_GPT_PASS\n");
#if defined(MMC_WRITE_PROBE)
        phase = 3;
        a64_mmc_start_write(&mmc, WRITE_SECTOR_OFFSET);
#else
        phase = 3;
#endif
    }
#endif
}

void fault_main(void)
{
    puts_uart("MMC0_FAIL_FAULT\n");
}
