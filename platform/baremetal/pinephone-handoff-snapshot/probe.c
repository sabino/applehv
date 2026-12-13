/* SPDX-License-Identifier: MIT
 * Original booti-entry reader. All state is captured before the initializer.
 * Writes: watchdog recovery, UART TX, bounded RSB read-command transport.
 * Optional owner-approved native RSB transport init writes only interface
 * mode/address. No PMIC power setting, clock/reset/mux, storage or DMA write.
 */
#include <stddef.h>
#include <stdint.h>
#include "rsb_snapshot.h"
#include "snapshot_plan.h"
static uint32_t read32(void *context, uintptr_t address)
{ (void)context; return *(volatile uint32_t *)address; }
static void write32(void *context, uintptr_t address, uint32_t value)
{
    (void)context; *(volatile uint32_t *)address = value;
    __asm__ volatile("dsb sy" ::: "memory");
}
static uint64_t counter(void *context)
{ (void)context; uint64_t x; __asm__ volatile("mrs %0, cntpct_el0" : "=r"(x)); return x; }
static void character(char c)
{
    volatile uint8_t *uart = (volatile uint8_t *)(uintptr_t)0x01c28000;
    for (unsigned i = 0; i < 1000000 && !(uart[0x14] & 0x20); ++i) {}
    uart[0] = (uint8_t)c;
}
static void print(const char *text) { while (*text) character(*text++); }
static void hex(uint32_t value, unsigned digits)
{
    static const char symbols[] = "0123456789abcdef";
    while (digits--) character(symbols[(value >> (digits * 4)) & 15u]);
}
static uint32_t be32(const uint8_t *p)
{ return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static int equal(const uint8_t *p, size_t bytes, const char *s)
{
    size_t i = 0;
    while (s[i]) { if (i >= bytes || p[i] != (uint8_t)s[i]) return 0; ++i; }
    return i < bytes && !p[i];
}
static int board(const uint8_t *fdt)
{
    if (!fdt || be32(fdt) != 0xd00dfeed) return 0;
    uint32_t size = be32(fdt + 4), off = be32(fdt + 8), names = be32(fdt + 12);
    uint32_t name_bytes = be32(fdt + 32), bytes = be32(fdt + 36);
    if (size < 40 || size > 0x100000 || off > size || bytes > size - off ||
        names > size || name_bytes > size - names) return 0;
    const uint8_t *p = fdt + off, *end = p + bytes; unsigned depth = 0;
    while ((size_t)(end - p) >= 4) {
        uint32_t type = be32(p); p += 4;
        if (type == 1) {
            while (p < end && *p) ++p;
            if (p == end) return 0;
            p = (const uint8_t *)(((uintptr_t)(p + 1) + 3) & ~(uintptr_t)3); ++depth;
        } else if (type == 2) {
            if (!depth) return 0;
            --depth;
        } else if (type == 3) {
            if ((size_t)(end - p) < 8) return 0;
            uint32_t n = be32(p), name = be32(p + 4); p += 8;
            if (n > (size_t)(end - p) || name >= name_bytes) return 0;
            if (depth == 1 && equal(fdt + names + name, name_bytes - name, "compatible")) {
                size_t i = 0;
                while (i < n) {
                    size_t first = i; while (i < n && p[i]) ++i;
                    if (i == n) return 0;
                    if (equal(p + first, i - first + 1, "pine64,pinephone") ||
                        equal(p + first, i - first + 1, "pine64,pinephone-1.1") ||
                        equal(p + first, i - first + 1, "pine64,pinephone-1.2")) return 1;
                    ++i;
                }
                return 0;
            }
            p = (const uint8_t *)(((uintptr_t)(p + n) + 3) & ~(uintptr_t)3);
        } else if (type == 9) return 0;
        else if (type != 4) return 0;
        if (p > end) return 0;
    }
    return 0;
}
static void rsb_state(const char *phase)
{
    uint32_t gate = read32(NULL, 0x01f01428), reset = read32(NULL, 0x01f014b0);
    print("AHV_RSB_STATE "); print(phase); print(" gate="); hex(gate, 8);
    print(" reset="); hex(reset, 8);
    if ((gate & 8u) && (reset & 8u)) {
        static const uint8_t fields[] = {0x00, 0x04, 0x08, 0x0c, 0x10, 0x1c, 0x28, 0x2c, 0x30};
        for (unsigned i = 0; i < sizeof(fields); ++i) {
            print(" reg"); hex(fields[i], 2); character('=');
            hex(read32(NULL, 0x01f03400u + fields[i]), 8);
        }
    } else print(" GATED_OR_RESET");
    character('\n');
}
void probe_main(const uint8_t *fdt)
{
    if (!board(fdt)) return;
    uint64_t el, midr; __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    __asm__ volatile("mrs %0, MIDR_EL1" : "=r"(midr));
    print("\nAHV_HANDOFF_BEGIN v1\nAHV_CPU "); hex((uint32_t)el, 8);
    character(' '); hex((uint32_t)midr, 8); character('\n');
    for (unsigned i = 0; i < sizeof(snapshot_mmio) / sizeof(snapshot_mmio[0]); ++i) {
        print("AHV_MMIO "); hex(snapshot_mmio[i], 8); character(' ');
        hex(read32(NULL, snapshot_mmio[i]), 8); character('\n');
    }
    for (unsigned i = 0; i < sizeof(snapshot_inner) / sizeof(snapshot_inner[0]); ++i) {
        const SnapshotInner *p = &snapshot_inner[i];
        print("AHV_INNER "); hex(p->address, 8); character(' ');
        if ((read32(NULL, p->gate) & p->mask) && (read32(NULL, p->reset) & p->mask))
            hex(read32(NULL, p->address), 8);
        else print("GATED_OR_RESET");
        character('\n');
    }
    AhvSnapshotIO io = {NULL, read32, write32, counter}; AhvSnapshotRSB rsb = {0};
    rsb_state("before");
#ifdef AHV_SNAPSHOT_NATIVE_RSB_INIT
    unsigned initialized = ahv_snapshot_rsb_native_init(&io);
    print("AHV_RSB_NATIVE_INIT ready="); hex(initialized, 8); character('\n');
    rsb_state("after_native_init");
    unsigned ready = initialized && ahv_snapshot_rsb_begin(&rsb, &io), errors = 0;
#else
    unsigned ready = ahv_snapshot_rsb_begin(&rsb, &io), errors = 0;
#endif
    print("AHV_RSB_BEGIN ready="); hex(ready, 8); character('\n');
    for (unsigned i = 0; i < sizeof(snapshot_axp); ++i) {
        uint8_t value;
        print("AHV_AXP "); hex(snapshot_axp[i], 2); character(' ');
        if (ready && ahv_snapshot_rsb_read(&rsb, snapshot_axp[i], &value)) hex(value, 2);
        else { print("ERROR"); ++errors; }
        character('\n');
    }
    rsb_state("after_reads");
    unsigned restored = ready && ahv_snapshot_rsb_end(&rsb);
    rsb_state("after_restore");
    print("AHV_HANDOFF_END pmic_errors="); hex(errors, 8);
    print(" rsb_restore="); hex(restored, 8); character('\n');
    print("AHV_HANDOFF_WAIT_FOR_EARLY_WDOG\n");
}
