/* SPDX-License-Identifier: MIT
 * AArch32 physical-timer PPI through selected A64 GIC register windows.
 * Original diagnostic; no Apple code or board firmware.
 */
#include <stdint.h>
#include <stddef.h>

#define UART0 0x01c28000u
#define UART_ALIAS 0xf1c28000u
#define GICD_ALIAS 0xf1c81000u
#define GICC_ALIAS 0xf1c82000u
#define TABLE_BASE 0x40400000u
#define MMIO_DESCRIPTOR 0x01c10416u
#define TIMER_PPI_ID 30u

static uintptr_t uart_base = UART0;
static uint64_t timebase_start = UINT64_MAX;

#ifdef APPLEHV_FIQ_PROBE
#define PROBE_NAME "APPLEHV_PINEPHONE_A32_FIQ_PROBE v1\n"
#define ROUTE_NAME "FIQ"
#define PASS_MARKER "A32_TIMER_FIQ_PASS\n"
#define FAILURE_PREFIX "A32_FIQ_PROBE_FAIL_"
#else
#define PROBE_NAME "APPLEHV_PINEPHONE_A32_IRQ_PROBE v3\n"
#define ROUTE_NAME "IRQ"
#define PASS_MARKER "A32_TIMER_IRQ_PASS\n"
#define FAILURE_PREFIX "A32_IRQ_PROBE_FAIL_"
#endif

extern uint32_t a53_timebase_frequency(void);
extern uint64_t a53_timebase_read(void);
extern void a53_timer_arm(uint32_t ticks);
extern void a53_timer_disarm(void);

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
    const char digits[] = "0123456789abcdef";
    puts_uart("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        putc_uart(digits[(value >> shift) & 15]);
    }
}

static void hex64(uint64_t value)
{
    hex32((uint32_t)(value >> 32));
    putc_uart(':');
    hex32((uint32_t)value);
}

static uint32_t enable_mmu(void)
{
    volatile uint32_t *table = (volatile uint32_t *)(uintptr_t)TABLE_BASE;
    for (unsigned i = 0; i < 4096; i++) {
        table[i] = 0;
    }
    /* 128 MiB QEMU RAM: identity-mapped Normal, uncached sections. */
    for (unsigned i = 0; i < 128; i++) {
        table[0x400 + i] = (0x40000000u + (i << 20)) | 0x1402u;
    }
    /* 1 MiB Device section: translated A64 UART/GIC window. */
    table[0xf1c] = MMIO_DESCRIPTOR;
    uint32_t zero = 0, domain = 1, control;
    __asm__ volatile("dsb sy\n"
                     "mcr p15, 0, %0, c2, c0, 0\n" /* TTBR0 */
                     "mcr p15, 0, %1, c2, c0, 2\n" /* TTBCR.N=0 */
                     "mcr p15, 0, %2, c3, c0, 0\n" /* Domain 0 client */
                     "mcr p15, 0, %1, c8, c7, 0\n" /* TLBIALL */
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

void probe_main(const void *fdt)
{
    uint32_t cpsr, frequency;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    puts_uart(PROBE_NAME "CPSR=");
    hex32(cpsr);
    puts_uart("\nFDT=");
    hex32((uintptr_t)fdt);
    puts_uart("\n");
    if ((cpsr & 0x1ff) != 0x1d3) {
        puts_uart(FAILURE_PREFIX "MODE\n");
        return;
    }

    uint32_t sctlr = enable_mmu();
    puts_uart("MMU_SCTLR=");
    hex32(sctlr);
    puts_uart("\nMMIO_DESCRIPTOR=");
    hex32(*(volatile uint32_t *)(uintptr_t)(TABLE_BASE + 0xf1c * 4));
    puts_uart("\nGICD_TYPER=");
    hex32(read32(GICD_ALIAS + 4));
    puts_uart("\n");

    write32(GICD_ALIAS, 0);
    write32(GICC_ALIAS, 0);
    write32(GICD_ALIAS + 0x100, 1u << TIMER_PPI_ID);
    write32(GICC_ALIAS + 4, 0xff);
#ifdef APPLEHV_FIQ_PROBE
    write32(GICC_ALIAS, 1u | (1u << 3)); /* Enable Group 0 and FIQEn. */
    puts_uart("GICC_CTLR=");
    hex32(read32(GICC_ALIAS));
    puts_uart("\n");
    if ((read32(GICC_ALIAS) & 9u) != 9u) {
        puts_uart(FAILURE_PREFIX "GICC_FIQEN\n");
        return;
    }
#else
    write32(GICC_ALIAS, 1);
#endif
    write32(GICD_ALIAS, 1);
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    frequency = a53_timebase_frequency();
    if (frequency < 1000 || frequency > 1000000000) {
        puts_uart(FAILURE_PREFIX "FREQUENCY\n");
        return;
    }
    puts_uart("CNTFRQ=");
    hex32(frequency);
    puts_uart("\n");
    timebase_start = a53_timebase_read();
    for (volatile unsigned i = 0; i < 1000; i++) {
    }
    uint64_t timebase_end = a53_timebase_read();
    puts_uart("TIMEBASE_START=");
    hex64(timebase_start);
    puts_uart("\nTIMEBASE_END=");
    hex64(timebase_end);
    puts_uart("\n");
    if (timebase_end <= timebase_start) {
        puts_uart(FAILURE_PREFIX "TIMEBASE\n");
        return;
    }
    puts_uart("A32_TIMEBASE_PASS\n");
    uint32_t ticks = frequency / 50; /* 20 ms */
    a53_timer_arm(ticks);
#ifdef APPLEHV_FIQ_PROBE
    __asm__ volatile("cpsie f" ::: "memory");
#else
    __asm__ volatile("cpsie i" ::: "memory");
#endif
    for (;;) {
        __asm__ volatile("wfe");
    }
}

static void interrupt_main(void)
{
    uint32_t id = read32(GICC_ALIAS + 0x00c) & 0x3ff;
    a53_timer_disarm();
    uint64_t timebase_irq = a53_timebase_read();
    write32(GICC_ALIAS + 0x010, id);
    puts_uart("TIMEBASE_" ROUTE_NAME "=");
    hex64(timebase_irq);
    puts_uart("\n");
    puts_uart(ROUTE_NAME "_ID=");
    hex32(id);
    puts_uart("\n");
    if (id != TIMER_PPI_ID) {
        puts_uart(FAILURE_PREFIX "ID\n");
    } else if (timebase_irq <= timebase_start) {
        puts_uart(FAILURE_PREFIX "TIMEBASE_" ROUTE_NAME "\n");
    } else {
        puts_uart(PASS_MARKER);
    }
}

#ifdef APPLEHV_FIQ_PROBE
void fiq_main(void)
{
    interrupt_main();
}
#else
void irq_main(void)
{
    interrupt_main();
}
#endif

void fault_main(void)
{
    puts_uart("A32_IRQ_PROBE_FAULT\n");
}
