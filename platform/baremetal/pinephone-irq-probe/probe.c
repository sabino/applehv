/* SPDX-License-Identifier: MIT
 * Original EL1 timer/GIC diagnostic for the A64 address contract.
 * It uses UART0 initialized by firmware; it is not an XNU loader.
 */
#include <stdint.h>
#include <stddef.h>

#define UART0 0x01c28000u
#define GICD  0x01c81000u
#define GICC  0x01c82000u
#define TIMER_PPI_ID 30u /* GIC PPI 14: 16 + 14 */

static uint32_t mmio_read(uintptr_t address)
{
    return *(volatile uint32_t *)address;
}

static void mmio_write(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

static void putc_uart(char c)
{
    for (unsigned i = 0; i < 1000000 &&
         !(mmio_read(UART0 + 0x14) & 0x20); i++) {
    }
    *(volatile uint8_t *)(uintptr_t)UART0 = (uint8_t)c;
}

static void puts_uart(const char *s)
{
    while (*s) {
        putc_uart(*s++);
    }
}

static void hex(uint64_t value)
{
    const char digits[] = "0123456789abcdef";
    puts_uart("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        putc_uart(digits[(value >> shift) & 15]);
    }
}

static uint64_t physical_count(void)
{
    uint64_t value;
    __asm__ volatile("mrs %0, cntpct_el0" : "=r"(value));
    return value;
}

void probe_main(const void *fdt)
{
    uint64_t el, frequency, now;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    puts_uart("APPLEHV_PINEPHONE_IRQ_PROBE v1\nEL=");
    hex(el);
    puts_uart("\nFDT=");
    hex((uintptr_t)fdt);
    puts_uart("\nGICD_TYPER=");
    hex(mmio_read(GICD + 4));
    puts_uart("\n");
    if (el != 4) {
        puts_uart("IRQ_PROBE_FAIL_EL\n");
        return;
    }

    /* Physical nonsecure timer PPI 14, interrupt ID 30. */
    mmio_write(GICD + 0x000, 0);
    mmio_write(GICC + 0x000, 0);
    mmio_write(GICD + 0x100, 1u << TIMER_PPI_ID);
    mmio_write(GICC + 0x004, 0xff);
    mmio_write(GICC + 0x000, 1);
    mmio_write(GICD + 0x000, 1);
    __asm__ volatile("dsb sy\n isb" ::: "memory");

    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frequency));
    if (frequency < 1000 || frequency > 1000000000) {
        puts_uart("IRQ_PROBE_FAIL_FREQUENCY\n");
        return;
    }
    puts_uart("CNTFRQ=");
    hex(frequency);
    puts_uart("\n");
    now = physical_count();
    uint64_t ticks = frequency / 50; /* 20 ms */
    __asm__ volatile("msr cntp_tval_el0, %0\n"
                     "msr cntp_ctl_el0, %1\n"
                     "isb" :: "r"(ticks), "r"((uint64_t)1) : "memory");
    __asm__ volatile("msr daifclr, #2" ::: "memory");
    while (physical_count() - now < frequency / 2) {
        __asm__ volatile("yield");
    }
    puts_uart("IRQ_PROBE_TIMEOUT\n");
}

void irq_main(void)
{
    uint32_t id = mmio_read(GICC + 0x00c) & 0x3ff;
    __asm__ volatile("msr cntp_ctl_el0, xzr\n isb" ::: "memory");
    mmio_write(GICC + 0x010, id);
    puts_uart("IRQ_ID=");
    hex(id);
    puts_uart("\n");
    puts_uart(id == TIMER_PPI_ID ? "EL1_TIMER_IRQ_PASS\n" :
                                  "IRQ_PROBE_FAIL_ID\n");
}

void fault_main(uint64_t esr, uint64_t far)
{
    puts_uart("IRQ_PROBE_FAULT ESR=");
    hex(esr);
    puts_uart(" FAR=");
    hex(far);
    puts_uart("\n");
}
