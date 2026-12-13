/* SPDX-License-Identifier: MIT
 * Synthetic test of the private 4A102 completion callback calling convention.
 */
#include <stdint.h>
#include <stddef.h>
#include "complete.h"

#define UART0 0x01c28000u
#define UART_ALIAS 0xf1c28000u
#define TABLE_BASE 0x40400000u
#define MMIO_DESCRIPTOR 0x01c10416u
#define TARGET_VALUE 0x11223344u
#define PARAMETER_VALUE 0x55667788u
#define STATUS_VALUE 0x89abcdefu
#define ACTUAL_LO 0x9abcdef0u
#define ACTUAL_HI 0x12345678u
#define R9_SENTINEL 0x13579bdfu
#define THUMB_R9_SENTINEL 0x0badc0deu
#define EABI_POISON 0xdeadbeefu

typedef struct {
    volatile uint32_t target;
    volatile uint32_t parameter;
    volatile uint32_t status;
    volatile uint32_t actual_lo;
    volatile uint32_t actual_hi;
} Capture;

/* Initialized data ensures the capture memory is present in the raw image. */
volatile Capture legacy_capture __attribute__((section(".data"))) = {
    0xa1a2a3a4u, 0xb1b2b3b4u, 0xc1c2c3c4u, 0xd1d2d3d4u, 0xe1e2e3e4u
};
volatile uint32_t abi_r9_observed __attribute__((section(".data"))) = 0;
volatile uint32_t abi_thumb_r9_observed __attribute__((section(".data"))) = 0;
volatile uint32_t abi_null_r9_observed __attribute__((section(".data"))) = 0;

extern void legacy_capture_receiver(void);
extern void abi_call_bridge(void);
extern void abi_call_thumb_bridge(void);
extern void abi_call_null(void);
extern void abi_call_direct_eabi(void);

static uintptr_t uart_base = UART0;

static uint32_t read32(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static void putc_uart(char ch)
{
    for (unsigned i = 0; i < 1000000 &&
         !(read32(uart_base + 0x14) & 0x20u); i++) {
    }
    *(volatile uint8_t *)uart_base = (uint8_t)ch;
}

static void puts_uart(const char *value)
{
    while (*value) {
        putc_uart(*value++);
    }
}

static void hex32(uint32_t value)
{
    static const char digits[] = "0123456789abcdef";
    puts_uart("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        putc_uart(digits[(value >> shift) & 15u]);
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

static int capture_matches(uint32_t target, uint32_t parameter,
                          uint32_t status, uint32_t low, uint32_t high)
{
    return legacy_capture.target == target &&
           legacy_capture.parameter == parameter &&
           legacy_capture.status == status &&
           legacy_capture.actual_lo == low &&
           legacy_capture.actual_hi == high;
}

static void save_capture(uint32_t saved[5])
{
    saved[0] = legacy_capture.target;
    saved[1] = legacy_capture.parameter;
    saved[2] = legacy_capture.status;
    saved[3] = legacy_capture.actual_lo;
    saved[4] = legacy_capture.actual_hi;
}

static int capture_unchanged(const uint32_t saved[5])
{
    return legacy_capture.target == saved[0] &&
           legacy_capture.parameter == saved[1] &&
           legacy_capture.status == saved[2] &&
           legacy_capture.actual_lo == saved[3] &&
           legacy_capture.actual_hi == saved[4];
}

void probe_main(const void *fdt)
{
    uint32_t cpsr, capture_before_null[5];
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    puts_uart("APPLEHV_PINEPHONE_STORAGE_ABI_PROBE v1\n");
    field("CPSR", cpsr);
    field("FDT", (uintptr_t)fdt);
    uint32_t sctlr = enable_mmu();
    field("MMU_SCTLR", sctlr);
    field("MMIO_DESCRIPTOR", MMIO_DESCRIPTOR);
    if ((cpsr & 0x1ffu) != 0x1d3u || !(sctlr & 1u)) {
        puts_uart("STORAGE_ABI_FAIL_ENTRY_OR_MMU\n");
        return;
    }

    abi_call_bridge();
    int bridge_ok = capture_matches(TARGET_VALUE, PARAMETER_VALUE,
                                    STATUS_VALUE, ACTUAL_LO, ACTUAL_HI);
    field("BRIDGE_TARGET", legacy_capture.target);
    field("BRIDGE_PARAMETER", legacy_capture.parameter);
    field("BRIDGE_STATUS", legacy_capture.status);
    field("BRIDGE_ACTUAL_LO", legacy_capture.actual_lo);
    field("BRIDGE_ACTUAL_HI", legacy_capture.actual_hi);
    field("BRIDGE_R9", abi_r9_observed);
    field("BRIDGE_VALUES_OK", bridge_ok ? 1u : 0u);
    field("BRIDGE_R9_PRESERVED", abi_r9_observed == R9_SENTINEL ? 1u : 0u);

    abi_call_thumb_bridge();
    int thumb_ok = capture_matches(TARGET_VALUE, PARAMETER_VALUE,
                                   STATUS_VALUE, ACTUAL_LO, ACTUAL_HI);
    field("THUMB_TARGET", legacy_capture.target);
    field("THUMB_PARAMETER", legacy_capture.parameter);
    field("THUMB_STATUS", legacy_capture.status);
    field("THUMB_ACTUAL_LO", legacy_capture.actual_lo);
    field("THUMB_ACTUAL_HI", legacy_capture.actual_hi);
    field("THUMB_R9", abi_thumb_r9_observed);
    field("THUMB_VALUES_OK", thumb_ok ? 1u : 0u);
    field("THUMB_R9_PRESERVED",
          abi_thumb_r9_observed == THUMB_R9_SENTINEL ? 1u : 0u);

    save_capture(capture_before_null);
    abi_call_null();
    int null_ok = capture_unchanged(capture_before_null) &&
                  abi_null_r9_observed == 0x2468ace0u;
    field("NULL_ACTION_NOOP", null_ok ? 1u : 0u);

    abi_call_direct_eabi();
    int negative_ok = legacy_capture.actual_lo == EABI_POISON &&
                      legacy_capture.actual_hi == ACTUAL_LO &&
                      (legacy_capture.actual_lo != ACTUAL_LO ||
                       legacy_capture.actual_hi != ACTUAL_HI);
    field("EABI_DIRECT_ACTUAL_LO", legacy_capture.actual_lo);
    field("EABI_DIRECT_ACTUAL_HI", legacy_capture.actual_hi);
    field("EABI_NEGATIVE_MISMATCH", negative_ok ? 1u : 0u);

    if (bridge_ok && abi_r9_observed == R9_SENTINEL && thumb_ok &&
        abi_thumb_r9_observed == THUMB_R9_SENTINEL && null_ok && negative_ok) {
        puts_uart("A32_STORAGE_ABI_PASS\n");
    } else {
        puts_uart("STORAGE_ABI_FAIL_ASSERTION\n");
    }
}

void fault_main(void)
{
    puts_uart("STORAGE_ABI_FAIL_FAULT\n");
}

void irq_main(void)
{
    puts_uart("STORAGE_ABI_FAIL_UNEXPECTED_IRQ\n");
}
