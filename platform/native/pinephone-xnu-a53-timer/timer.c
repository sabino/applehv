/* SPDX-License-Identifier: MIT
 * Original A53 timer/GIC adapter for the observed 32-bit XNU timebase ABI.
 * The caller supplies XNU's I/O mapper and callback installer. This file
 * contains no Apple binary data or firmware modification.
 */
#include <stdint.h>

#define A64_GICD_PHYS 0x01c81000u
#define A64_GICC_PHYS 0x01c82000u
#define GIC_WINDOW_BYTES 0x1000u
#define TIMER_PPI_ID 30u
#define DEFERRED_CLOCK_SGI_ID 1u

/* Observed 4A102 per-CPU IRQ callback fields used by _fleh_irq. */
#define CPU_IRQ_HANDLER_OFFSET 0xa4u
#define CPU_IRQ_ARG0_OFFSET 0xb0u
#define CPU_IRQ_ARG1_OFFSET 0xb4u

typedef uintptr_t (*io_map_fn)(uintptr_t physical, uintptr_t size);
typedef void (*timebase_init_fn)(void *cpu_data, const uintptr_t callbacks[4],
                                 uintptr_t gicc_base, uint32_t flags);

extern void a53_xnu_fiq_handler(void);
extern void a53_xnu_irq_handler(void);
extern uint64_t a53_xnu_get_timebase(void);
extern uint32_t a53_xnu_get_decrementer(void);
extern void a53_xnu_set_decrementer(uint32_t ticks);

static volatile uint32_t *gic_register(uintptr_t base, unsigned offset)
{
    return (volatile uint32_t *)(base + offset);
}

uint32_t a53_xnu_timer_init(void *cpu_data, io_map_fn map,
                             timebase_init_fn install)
{
    if (!cpu_data || !map || !install) {
        return 0;
    }

    uintptr_t gicd = map(A64_GICD_PHYS, GIC_WINDOW_BYTES);
    uintptr_t gicc = map(A64_GICC_PHYS, GIC_WINDOW_BYTES);
    if (!gicd || !gicc) {
        return 0;
    }

    /* PPI 30 is Group 0 FIQ; SGI 1 is Group 1 IRQ. */
    *gic_register(gicd, 0x000) = 0;
    *gic_register(gicc, 0x000) = 0;
    uint32_t group = *gic_register(gicd, 0x080);
    group &= ~(1u << TIMER_PPI_ID);
    group |= 1u << DEFERRED_CLOCK_SGI_ID;
    *gic_register(gicd, 0x080) = group;
    *gic_register(gicd, 0x100) = (1u << TIMER_PPI_ID) |
                                  (1u << DEFERRED_CLOCK_SGI_ID);
    *gic_register(gicc, 0x004) = 0xff;
    /* QEMU's GICv2 secure-style interface needs AckCtl for Group 1 IAR. */
    *gic_register(gicc, 0x000) = 15; /* Groups 0/1, AckCtl, FIQEn. */
    *gic_register(gicd, 0x000) = 3;
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    if ((*gic_register(gicc, 0x000) & 15u) != 15u) {
        return 0;
    }

    const uintptr_t callbacks[4] = {
        (uintptr_t)a53_xnu_fiq_handler,
        (uintptr_t)a53_xnu_get_timebase,
        (uintptr_t)a53_xnu_get_decrementer,
        (uintptr_t)a53_xnu_set_decrementer,
    };
    install(cpu_data, callbacks, gicc, gicd);
    volatile uint32_t *cpu = cpu_data;
    cpu[CPU_IRQ_ARG0_OFFSET / 4] = gicc;
    cpu[CPU_IRQ_ARG1_OFFSET / 4] = gicd;
    cpu[CPU_IRQ_HANDLER_OFFSET / 4] = (uintptr_t)a53_xnu_irq_handler;
    return 1;
}
