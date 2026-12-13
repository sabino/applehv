/* SPDX-License-Identifier: MIT
 * Single-core nonsecure GICv2 timer path for the observed 4A102 clock ABI.
 * Secure firmware must assign PPI30 to Group1 and permit NS PMR access.
 * This does not program protected group registers or synthesize FIQ frames.
 */
#include <stdint.h>

#define TIMER_MASK ((1u << 27) | (1u << 30))
typedef uintptr_t (*io_map_fn)(uintptr_t, uintptr_t);
typedef void (*timebase_init_fn)(void *, const uintptr_t[4], uintptr_t, uint32_t);
extern void a53_xnu_ns_irq_handler(void);
extern void a53_xnu_ns_unexpected_fiq(void);
extern uint64_t a53_xnu_get_timebase(void);
extern uint32_t a53_xnu_get_decrementer(void);
extern void a53_xnu_set_decrementer(uint32_t);

/* Word offsets are also used by the original assembly IRQ entry. */
volatile uint32_t a53_xnu_ns_state[8];
/* cpu, GICC, GICD, IRQ count, clock-return count, last IAR, failure, ready */
static volatile uint32_t *reg(uintptr_t base, uint32_t offset)
{
    return (volatile uint32_t *)(base + offset);
}
uint32_t a53_xnu_ns_timer_init(void *cpu, io_map_fn map, timebase_init_fn install)
{
    if (!cpu || !map || !install || a53_xnu_ns_state[7]) return 0;
    uintptr_t d = map(0x01c81000, 0x1000);
    uintptr_t c = map(0x01c82000, 0x1000);
    if (!d || !c) return 0;
    uint32_t masked = 2;
    __asm__ volatile("mcr p15, 0, %0, c14, c2, 1\n"
                     "mcr p15, 0, %0, c14, c3, 1\n isb"
                     :: "r"(masked) : "memory");
    *reg(c, 0) = 0;
    *reg(d, 0) = 0;
    *reg(d, 0x180) = TIMER_MASK;
    *reg(d, 0x280) = TIMER_MASK;
    *reg(d, 0x380) = TIMER_MASK;
    *(volatile uint8_t *)(d + 0x400 + 30) = 0x80;
    *reg(c, 4) = 0xff;
    *reg(c, 8) = 0;
    a53_xnu_ns_state[0] = (uintptr_t)cpu;
    a53_xnu_ns_state[1] = c;
    a53_xnu_ns_state[2] = d;
    for (unsigned i = 3; i < 8; ++i) a53_xnu_ns_state[i] = 0;
    const uintptr_t callbacks[4] = {
        (uintptr_t)a53_xnu_ns_unexpected_fiq,
        (uintptr_t)a53_xnu_get_timebase,
        (uintptr_t)a53_xnu_get_decrementer,
        (uintptr_t)a53_xnu_set_decrementer,
    };
    install(cpu, callbacks, c, d);
    volatile uint32_t *words = cpu;
    words[0xb0 / 4] = c;
    words[0xb4 / 4] = d;
    words[0xa4 / 4] = (uintptr_t)a53_xnu_ns_irq_handler;
    *reg(d, 0x100) = 1u << 30;
    *reg(c, 0) = 1;
    *reg(d, 0) = 1;
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    if (!(*reg(d, 0x100) & (1u << 30)) || *reg(c, 4) < 0x80 ||
        !(*reg(c, 0) & 1u) || !(*reg(d, 0) & 1u)) {
        a53_xnu_ns_state[6] = 1;
        return 0;
    }
    a53_xnu_ns_state[7] = 1;
    return 1;
}
