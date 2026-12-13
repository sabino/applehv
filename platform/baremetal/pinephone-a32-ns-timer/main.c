/* SPDX-License-Identifier: MIT
 * Original bounded nonsecure GICv2/CNTP diagnostic. No Apple software.
 * EL3 must assign PPI30 to Group1 and expose the NS priority mask first.
 */
#include "handoff.h"
#include "framebuffer_console.h"
#include <stdint.h>

#define GICD 0x01c81000u
#define GICC 0x01c82000u
#define TIMER_BITS ((1u << 27) | (1u << 30))
static volatile uint32_t ticks, unexpected;
static uint32_t interval;

static volatile uint32_t *reg(uint32_t base, uint32_t off)
{
    return (volatile uint32_t *)(uintptr_t)(base + off);
}
static void event(uint32_t kind, uint32_t value)
{
    volatile uint32_t *j = (volatile uint32_t *)AHV_A32_JOURNAL_BASE;
    if (j[0] != 0x31564841u || j[1] != 1 || j[2] != 508 || j[7] != 32)
        return;
    uint32_t seq = j[3];
    if (seq >= 508) return;
    j[8 + seq * 2 + 1] = 0;
    j[8 + seq * 2] = kind << 24 | (value & 0xffffffu);
    __asm__ volatile("dmb sy" ::: "memory");
    j[8 + seq * 2 + 1] = seq + 1;
    __asm__ volatile("dmb sy" ::: "memory");
    if (kind == 1) j[5] = value;
    j[3] = seq + 1;
    if (seq + 1 == 508) j[4] = 1;
    __asm__ volatile("dmb sy" ::: "memory");
}
static void word(uint32_t value)
{
    event(3, value & 0xffffu);
    event(3, value >> 16);
}
static uint64_t counter(void)
{
    uint32_t low, high;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(low), "=r"(high));
    return (uint64_t)high << 32 | low;
}
static void stop_timers(void)
{
    uint32_t masked = 2;
    __asm__ volatile("mcr p15, 0, %0, c14, c2, 1\n"
                     "mcr p15, 0, %0, c14, c3, 1\n isb"
                     :: "r"(masked) : "memory");
}
static void arm_timer(void)
{
    uint32_t enable = 1;
    __asm__ volatile("mcr p15, 0, %0, c14, c2, 0\n"
                     "mcr p15, 0, %1, c14, c2, 1\n isb"
                     :: "r"(interval), "r"(enable) : "memory");
}
void a32_timer_irq(void)
{
    uint32_t ack = *reg(GICC, 0xc);
    uint32_t id = ack & 1023u;
    if (id >= 1020) return;
    if (id == 30) {
        stop_timers();
        ticks++;
        event(1, 93);
        word(ack);
        word(ticks);
        if (ticks < 3) arm_timer();
    } else {
        unexpected = id + 1;
        *reg(GICC, 0) = 0;
    }
    *reg(GICC, 0x10) = ack;
    __asm__ volatile("dsb sy" ::: "memory");
}
void a32_timer_main(const AhvFbHandoff *handoff)
{
    AhvFbConsole console;
    uint32_t cpsr, sctlr, freq, ctlp, ctlv;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    event(1, 90); word(cpsr); word(sctlr);
    if ((cpsr & 0x1ffu) != 0x1d3u || (sctlr & 5u) ||
        (uintptr_t)handoff != AHV_A32_DESCRIPTOR_BASE ||
        !ahv_fb_handoff_validate(handoff, AHV_A32_DESCRIPTOR_BASE)) {
        event(1, 95); word(1); return;
    }
    __asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(freq));
    __asm__ volatile("mrc p15, 0, %0, c14, c2, 1" : "=r"(ctlp));
    __asm__ volatile("mrc p15, 0, %0, c14, c3, 1" : "=r"(ctlv));
    word(freq); word(ctlp); word(ctlv);
    stop_timers();
    if (!ahv_fbcon_init(&console, (void *)(uintptr_t)handoff->framebuffer_base,
                       720, 1440, 2880, handoff->framebuffer_allocation_bytes,
                       4, 0xffe8f4fa, 0xff091424)) {
        event(1, 95); word(2); return;
    }
    ahv_fbcon_clear(&console);
    ahv_fbcon_write(&console, " AARCH32 NONSECURE TIMER\n\n IRQ TEST START\n");
    __asm__ volatile("dsb sy" ::: "memory");
    event(1, 91);
    uint32_t typer = *reg(GICD, 4);
    word(typer); word(*reg(GICD, 0)); word(*reg(GICC, 0));
    word(*reg(GICD, 0x80)); word(*reg(GICC, 4));
    *reg(GICC, 0) = 0;
    *reg(GICD, 0) = 0;
    for (uint32_t bank = 0; bank <= (typer & 31u); bank++)
        *reg(GICD, 0x180 + bank * 4) = 0xffffffffu;
    *reg(GICD, 0x280) = TIMER_BITS;
    *reg(GICD, 0x380) = TIMER_BITS;
    /* PPI30 byte priority; leave neighboring interrupt priorities intact. */
    volatile uint8_t *priority = (volatile uint8_t *)(uintptr_t)(GICD + 0x400 + 30);
    *priority = 0x80;
    *reg(GICC, 4) = 0xff;
    *reg(GICC, 8) = 0;
    *reg(GICD, 0x100) = 1u << 30;
    *reg(GICC, 0) = 1; /* Nonsecure view: EnableGrp1, EOImodeNS=0. */
    *reg(GICD, 0) = 1; /* Nonsecure view: EnableGrp1. */
    __asm__ volatile("dsb sy\n isb" ::: "memory");
    event(1, 92); word(*reg(GICD, 0)); word(*reg(GICC, 0));
    word(*reg(GICD, 0x100)); word(*reg(GICC, 4)); word(*priority);
    if (freq < 4 || freq > 1000000000u) {
        event(1, 95); word(3); return;
    }
    interval = freq / 4;
    uint64_t start = counter();
    arm_timer();
    __asm__ volatile("cpsie i\n isb" ::: "memory");
    while (ticks < 3 && !unexpected && counter() - start < (uint64_t)freq * 2)
        __asm__ volatile("nop");
    __asm__ volatile("cpsid i\n isb" ::: "memory");
    stop_timers();
    *reg(GICD, 0x180) = TIMER_BITS;
    __asm__ volatile("dsb sy" ::: "memory");
    uint64_t elapsed = counter() - start;
    __asm__ volatile("mrc p15, 0, %0, c14, c2, 1" : "=r"(ctlp));
    __asm__ volatile("mrc p15, 0, %0, c14, c3, 1" : "=r"(ctlv));
    event(1, 97);
    word(ticks); word(unexpected);
    word((uint32_t)elapsed); word((uint32_t)(elapsed >> 32));
    word(ctlp); word(ctlv);
    if (ticks == 3 && !unexpected) {
        ahv_fbcon_write(&console, "\n THREE TIMER IRQs\n\n PASS - RETURNING TO FEL\n");
        event(1, 94);
    } else {
        ahv_fbcon_write(&console, "\n TIMER IRQ FAILED\n\n RETURNING TO FEL\n");
        event(1, 95);
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
