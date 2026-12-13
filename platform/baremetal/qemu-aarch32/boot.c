/* SPDX-License-Identifier: MIT
 * QEMU virt only. EL2 is a diagnostic launcher/observer, not the target OS.
 * No stage 2, Apple code, virtual devices, firmware services or disk access.
 */
#include <stdint.h>
#include "contract.h"
#ifndef NEGATIVE_CONTROL
#define NEGATIVE_CONTROL 0
#endif
extern void el2_vectors(void);
extern void enter_a32(uint64_t negative) __attribute__((noreturn));
static void putc_uart(char c) {
    while (*(volatile uint32_t *)0x09000018 & (1u << 5)) {}
    *(volatile uint32_t *)0x09000000 = (unsigned char)c;
}
static void puts_uart(const char *s) { while (*s) putc_uart(*s++); }
static void value(const char *name, uint64_t n) {
    const char *digits = "0123456789abcdef";
    puts_uart(name); puts_uart("=0x");
    for (int i = 60; i >= 0; i -= 4) putc_uart(digits[(n >> i) & 15]);
    putc_uart('\n');
}
static void stop(void) __attribute__((noreturn));
static void stop(void) { for (;;) __asm__ volatile("wfe"); }
static uint32_t result(unsigned offset) {
    return *(volatile uint32_t *)(uintptr_t)(REPORT_BASE + offset);
}
static unsigned check(const char *name, int ok) {
    puts_uart(name); puts_uart(ok ? "=PASS\n" : "=FAIL\n"); return !!ok;
}
void boot_main(void) {
    uint64_t el, pfr, control;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    __asm__ volatile("mrs %0, ID_AA64PFR0_EL1" : "=r"(pfr));
    puts_uart("APPLEHV ORIGINAL AARCH32 CPU TEST v2\n");
    value("CurrentEL", el); value("ID_AA64PFR0_EL1", pfr);
    if (el != 8 || ((pfr >> 4) & 15) != 2) {
        puts_uart("ENTRY_CAPABILITY_FAIL\nCPU_TEST_FAIL\n"); stop();
    }
    __asm__ volatile("msr vbar_el2, %0" :: "r"(el2_vectors) : "memory");
    /* RW=0: lower EL uses A32; VM=0: no stage-2 translation; no CP15 traps. */
    __asm__ volatile("msr hcr_el2, xzr\nmsr cptr_el2, xzr\nisb" ::: "memory");
    __asm__ volatile("mrs %0, sctlr_el1" : "=r"(control));
    /* Clear M,A,C,I,V,WXN,EE,TRE,AFE,TE; preserve implementation RES1 bits. */
    control &= ~UINT64_C(0x72083007);
    __asm__ volatile("msr sctlr_el1, %0\nisb" :: "r"(control) : "memory");
    for (unsigned i = 0; i < REPORT_BYTES; i += 4)
        *(volatile uint32_t *)(uintptr_t)(REPORT_BASE + i) = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    value("NEGATIVE_CONTROL", NEGATIVE_CONTROL);
    enter_a32(NEGATIVE_CONTROL);
}
void report_exception(uint64_t vector, uint64_t esr, uint64_t pc, uint64_t psr) {
    uint64_t hcr;
    __asm__ volatile("mrs %0, hcr_el2" : "=r"(hcr));
    value("VECTOR", vector); value("ESR_EL2", esr);
    value("ELR_EL2", pc); value("SPSR_EL2", psr); value("HCR_EL2", hcr);
    value("MIDR", result(R_MIDR)); value("MMFR0", result(R_MMFR0));
    value("SVC_CPSR", result(R_SVC)); value("THUMB_SAVED_CPSR", result(R_THUMB));
    value("INITIAL_SCTLR", result(R_INITIAL_SCTLR));
    value("MMU_SCTLR", result(R_MMU_SCTLR));
    value("UDF_COUNT", result(R_UDF_COUNT)); value("PPMR_RESULT", result(R_PPMR_RESULT));
    value("PPMR_VALUE", result(R_PPMR_VALUE));
    value("ALIAS_VALUE", result(R_ALIAS_VALUE));
    value("DFSR", result(R_DFSR)); value("DFAR", result(R_DFAR));
    value("UART_DESCRIPTOR", result(R_UART_DESCRIPTOR));
    value("UNEXPECTED_FAULT", result(R_FAILURE));
    if (NEGATIVE_CONTROL) {
        puts_uart(vector == 0x600 && esr == 0x4a000054 &&
                   result(R_MAGIC) == REPORT_MAGIC && result(R_FAILURE) == 1 &&
                   result(R_DONE) == 0 ? "NEGATIVE_CONTROL_PASS\n" : "NEGATIVE_CONTROL_FAIL\n");
        stop();
    }
    unsigned passes = 0;
    passes += check("A32_SVC_ENTRY", result(R_MAGIC) == REPORT_MAGIC &&
                    (result(R_SVC) & 0x1ff) == 0x1d3);
    passes += check("THUMB_INTERWORK", (result(R_THUMB) & 0x1ff) == 0x1f3);
    passes += check("UNDEFINED_RETURN", result(R_UDF_COUNT) == 1 &&
                    (result(R_UND_MODE) & 31) == 0x1b &&
                    (result(R_UND_SPSR) & 0x1ff) == 0x1d3);
    passes += check("SHORT_DESCRIPTOR_ALIAS", (result(R_MMU_SCTLR) & 0x1005) == 1 &&
                    result(R_ALIAS_VALUE) == DATA_PATTERN);
    passes += check("TRANSLATION_FAULT_RETURN", result(R_ABORT_COUNT) == 1 &&
                    (result(R_DFSR) & 0x40f) == 5 && result(R_DFAR) == BAD_ADDRESS &&
                    (result(R_ABT_MODE) & 31) == 0x17 &&
                    (result(R_ABT_SPSR) & 0x1ff) == 0x1d3 &&
                    (result(R_FINAL_SVC) & 0x1ff) == 0x1d3);
    passes += check("CONTROLLED_HVC_RETURN", vector == 0x600 && esr == 0x4a000053 &&
                    pc == result(R_EXIT_PC) && (psr & 0x1ff) == 0x1d3 && hcr == 0 &&
                    result(R_DONE) == 1 && result(R_FAILURE) == 0);
    passes += check("DEVICE_MAPPED_UART", result(R_UART_DESCRIPTOR) == UART_DESCRIPTOR &&
                    result(R_UART_DONE) == 1 && (result(R_MMU_SCTLR) & 1) == 1);
    unsigned ppmr = result(R_PPMR_RESULT);
    puts_uart(ppmr == 1 ? "LEGACY_PPMR=UNDEFINED\n" :
              ppmr == 2 ? "LEGACY_PPMR=READ_COMPLETED\n" : "LEGACY_PPMR=UNRESOLVED\n");
    puts_uart(passes == 7 && (ppmr == 1 || ppmr == 2) ? "CPU_TEST_PASS\n" : "CPU_TEST_FAIL\n");
    puts_uart("QEMU_TCG_ONLY; NO_APPLE_CODE; NO_PINEPHONE_EXECUTION\n");
    stop();
}
