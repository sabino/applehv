/* SPDX-License-Identifier: MIT
 * Early boot probe. It uses only the console that firmware already initialized.
 * Only the PinePhone's green/blue LED GPIO pins are changed after FDT match.
 * No clocks, PMIC, storage or display registers are written.
 */
#include <stdint.h>
#include <stddef.h>

enum { FDT_BEGIN_NODE = 1, FDT_END_NODE = 2, FDT_PROP = 3,
       FDT_NOP = 4, FDT_END = 9 };
enum { BOARD_UNKNOWN, BOARD_VIRT, BOARD_PINEPHONE };
static volatile uint8_t *uart;
static unsigned board;

static uint32_t be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static int name_eq(const uint8_t *s, size_t n, const char *name) {
    size_t i = 0;
    while (name[i]) {
        if (i >= n || s[i] != (uint8_t)name[i]) return 0;
        i++;
    }
    return i < n && s[i] == 0;
}

static int compat_has(const uint8_t *s, size_t n, const char *name) {
    size_t i = 0;
    while (i < n) {
        size_t start = i;
        while (i < n && s[i]) i++;
        if (i == n) return 0;
        if (name_eq(s + start, i - start + 1, name)) return 1;
        i++;
    }
    return 0;
}

/* Read only the root compatible property. Bounds are checked before any MMIO. */
static unsigned identify_board(const uint8_t *fdt) {
    if (!fdt || be32(fdt) != 0xd00dfeed) return BOARD_UNKNOWN;
    uint32_t total = be32(fdt + 4), struct_off = be32(fdt + 8);
    uint32_t strings_off = be32(fdt + 12), strings_len = be32(fdt + 32);
    uint32_t struct_len = be32(fdt + 36);
    if (total < 40 || total > (1u << 20) || struct_off > total ||
        struct_len > total - struct_off || strings_off > total ||
        strings_len > total - strings_off) return BOARD_UNKNOWN;
    const uint8_t *p = fdt + struct_off, *end = p + struct_len;
    const uint8_t *strings = fdt + strings_off;
    unsigned depth = 0;
    while ((size_t)(end - p) >= 4) {
        uint32_t token = be32(p); p += 4;
        if (token == FDT_BEGIN_NODE) {
            if (p >= end) return BOARD_UNKNOWN;
            while (p < end && *p) p++;
            if (p == end) return BOARD_UNKNOWN;
            p = (const uint8_t *)(((uintptr_t)(p + 1) + 3) & ~(uintptr_t)3);
            depth++;
        } else if (token == FDT_END_NODE) {
            if (!depth) return BOARD_UNKNOWN;
            depth--;
        } else if (token == FDT_PROP) {
            if ((size_t)(end - p) < 8) return BOARD_UNKNOWN;
            uint32_t len = be32(p), off = be32(p + 4); p += 8;
            if (len > (size_t)(end - p) || off >= strings_len) return BOARD_UNKNOWN;
            if (depth == 1 && name_eq(strings + off, strings_len - off, "compatible")) {
                if (compat_has(p, len, "linux,dummy-virt")) return BOARD_VIRT;
                if (compat_has(p, len, "pine64,pinephone") ||
                    compat_has(p, len, "pine64,pinephone-1.0") ||
                    compat_has(p, len, "pine64,pinephone-1.1") ||
                    compat_has(p, len, "pine64,pinephone-1.2")) return BOARD_PINEPHONE;
            }
            p = (const uint8_t *)(((uintptr_t)(p + len) + 3) & ~(uintptr_t)3);
        } else if (token == FDT_END) {
            break;
        } else if (token != FDT_NOP) {
            return BOARD_UNKNOWN;
        }
        if (p > end) return BOARD_UNKNOWN;
    }
    return BOARD_UNKNOWN;
}

static void putc_uart(char c) {
    if (board == BOARD_VIRT) {
        for (unsigned i = 0; i < 1000000 && (*(volatile uint32_t *)(uart + 0x18) & 0x20); ++i) {}
        *(volatile uint32_t *)uart = (uint8_t)c;
    } else {
        for (unsigned i = 0; i < 1000000 && !(uart[0x14] & 0x20); ++i) {}
        uart[0] = (uint8_t)c;
    }
}
static void puts_uart(const char *s) { while (*s) putc_uart(*s++); }
static void hex(uint64_t x) {
    const char *digits = "0123456789abcdef";
    puts_uart("0x");
    for (int i = 60; i >= 0; i -= 4) putc_uart(digits[(x >> i) & 15]);
}

static void pinephone_signal_entry(void) {
    /* PinePhone status LEDs are PD18 (green) and PD20 (blue). U-Boot's
     * existing JumpDrive script already sets PD18. Change only those GPIO
     * bits so entry is visible without a UART cable. A64 PIO manual:
     * PIO base 0x01c20800, PD_CFG2 +0x74, PD_DAT +0x7c. */
    volatile uint32_t *cfg = (volatile uint32_t *)(uintptr_t)0x01c20874;
    volatile uint32_t *data = (volatile uint32_t *)(uintptr_t)0x01c2087c;
    uint32_t value = *cfg;
    value &= ~((7u << 8) | (7u << 16));
    value |= (1u << 8) | (1u << 16); /* both pins as output */
    *cfg = value;
    *data = (*data & ~(1u << 18)) | (1u << 20);
    __asm__ volatile("dsb sy" ::: "memory");
}

void probe_main(const uint8_t *fdt) {
    board = identify_board(fdt);
    if (board == BOARD_UNKNOWN) return;
    if (board == BOARD_PINEPHONE) pinephone_signal_entry();
    uart = (volatile uint8_t *)(uintptr_t)(board == BOARD_VIRT ? 0x09000000 : 0x01c28000);
    uint64_t el, midr, mpidr;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    __asm__ volatile("mrs %0, MIDR_EL1" : "=r"(midr));
    __asm__ volatile("mrs %0, MPIDR_EL1" : "=r"(mpidr));
    puts_uart("APPLEHV_ARM64_BOOT_PROBE v1\nBOARD=");
    puts_uart(board == BOARD_VIRT ? "QEMU_VIRT\n" : "PINEPHONE\n");
    puts_uart("CURRENT_EL="); hex(el); puts_uart("\nMIDR="); hex(midr);
    puts_uart("\nMPIDR="); hex(mpidr); puts_uart("\nFDT=");
    hex((uintptr_t)fdt); puts_uart("\nBOOT_PROBE_PASS\n");
}
