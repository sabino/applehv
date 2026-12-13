/* SPDX-License-Identifier: MIT
 * Original single-core nonsecure GICv2 / architectural timer adapter.
 * Stock 10B500 IRQ frame creation, clock interrupt and return remain in place.
 */
#include <stdint.h>

extern uintptr_t xnu_io_map(uintptr_t, uintptr_t);
extern void xnu_timebase_install(void *, const uintptr_t[4], uintptr_t, uint32_t);
extern void xnu_irq_install(uintptr_t, uintptr_t, uintptr_t, uintptr_t, uint32_t);
extern void xnu_clock_interrupt(void);
extern uint64_t ios6_get_timebase(void);
extern uint32_t ios6_get_decrementer(void);
extern void ios6_set_decrementer(uint32_t);
extern void ios6_unexpected_fiq(void);

/* cpu, GICC, GICD, IRQ count, stock clock returns, first unexpected IAR,
 * ready, measured CNTFRQ, last stock current_thread pointer, changes observed.
 * Read by QMP, never treated as a fake guest device. */
volatile uint32_t ios6_timer_state[10];

static volatile uint32_t *reg(uintptr_t base, uint32_t offset)
{
    return (volatile uint32_t *)(base + offset);
}

static void ios6_irq(uintptr_t nub, uint32_t source, uintptr_t target, uintptr_t refcon)
{
    (void)nub; (void)source;
    uint32_t iar = *reg(target, 0x0c);
    uint32_t id = iar & 1023u;
    if (id == 1023) return;
    if (id != 30) {
        if (!ios6_timer_state[5]) ios6_timer_state[5] = iar;
        if (id >= 16 && id < 1020)
            *reg(refcon, 0x180 + (id / 32) * 4) = 1u << (id % 32);
        *reg(target, 0x10) = iar;
        __asm__ volatile("dsb sy" ::: "memory");
        return;
    }
    uint32_t masked = 2;
    __asm__ volatile("mcr p15, 0, %0, c14, c2, 1\n isb"
                     :: "r"(masked) : "memory");
    *reg(target, 0x10) = iar;
    __asm__ volatile("dsb sy" ::: "memory");
    *(volatile uint32_t *)(ios6_timer_state[0] + 0x74) = UINT32_MAX;
    uint32_t thread;
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 4" : "=r"(thread));
    if (ios6_timer_state[8] && ios6_timer_state[8] != thread)
        ++ios6_timer_state[9];
    ios6_timer_state[8] = thread;
    ++ios6_timer_state[3];
    xnu_clock_interrupt();
    ++ios6_timer_state[4];
}

int ios6_timer_init(void *cpu)
{
    if (!cpu || ios6_timer_state[6]) return 0;
    uintptr_t d = xnu_io_map(0x01c81000, 0x1000);
    uintptr_t c = xnu_io_map(0x01c82000, 0x1000);
    if (!d || !c) return 0;
    uint32_t masked = 2;
    __asm__ volatile("mcr p15, 0, %0, c14, c2, 1\n"
                     "mcr p15, 0, %0, c14, c3, 1\n isb"
                     :: "r"(masked) : "memory");
    uint32_t frequency;
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(frequency));
    ios6_timer_state[7] = frequency;
    if (frequency != 24000000) return 0;
    *reg(c, 0) = 0;
    *reg(d, 0) = 0;
    uint32_t mask = (1u << 27) | (1u << 30);
    *reg(d, 0x180) = mask;
    *reg(d, 0x280) = mask;
    *reg(d, 0x380) = mask;
    *(volatile uint8_t *)(d + 0x400 + 30) = 0x80;
    *reg(c, 4) = 0xff;
    *reg(c, 8) = 0;
    ios6_timer_state[0] = (uintptr_t)cpu;
    ios6_timer_state[1] = c;
    ios6_timer_state[2] = d;
    const uintptr_t callbacks[4] = {
        (uintptr_t)ios6_unexpected_fiq, (uintptr_t)ios6_get_timebase,
        (uintptr_t)ios6_get_decrementer, (uintptr_t)ios6_set_decrementer,
    };
    xnu_timebase_install(cpu, callbacks, c, d);
    xnu_irq_install(c, d, 0, (uintptr_t)ios6_irq, 0);
    *reg(d, 0x100) = 1u << 30;
    *reg(c, 0) = 1;
    *reg(d, 0) = 1;
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    if (!(*reg(d, 0x100) & (1u << 30)) || *reg(c, 4) < 0x80 ||
        !(*reg(c, 0) & 1u) || !(*reg(d, 0) & 1u)) return 0;
    ios6_timer_state[6] = 1;
    return 1;
}
