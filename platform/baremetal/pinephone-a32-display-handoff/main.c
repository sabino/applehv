/* SPDX-License-Identifier: MIT
 * Display-only physical handoff sentinel. No board peripheral setup.
 */
#include "handoff.h"
#include "framebuffer_console.h"

#include <stdint.h>

#define AHV_JOURNAL_MAGIC 0x31564841u /* "AHV1" */
#define AHV_JOURNAL_CAPACITY 508u

static void barrier(void)
{
    __asm__ volatile("dmb sy" ::: "memory");
}

static void journal_event(uint32_t kind, uint32_t payload)
{
    volatile uint32_t *j = (volatile uint32_t *)AHV_A32_JOURNAL_BASE;
    if (j[0] != AHV_JOURNAL_MAGIC || j[1] != 1u ||
        j[2] != AHV_JOURNAL_CAPACITY || j[7] != 32u) return;
    uint32_t sequence = j[3];
    if (sequence >= AHV_JOURNAL_CAPACITY) return; /* Preserve first window. */
    volatile uint32_t *record = j + 8u + sequence * 2u;
    record[1] = 0;
    record[0] = (kind << 24) | (payload & 0x00ffffffu);
    barrier();
    record[1] = sequence + 1u;
    barrier();
    if (kind == 1u) j[5] = payload;
    j[3] = sequence + 1u;
    if (j[3] == AHV_JOURNAL_CAPACITY) j[4] = 1u;
    barrier();
}

static void stage(uint32_t id)
{
    journal_event(1u, id);
}

static void status(int32_t value)
{
    journal_event(3u, (uint32_t)value);
}

void a32_display_main(const AhvFbHandoff *handoff)
{
    uint32_t cpsr, sctlr;
    AhvFbConsole console;
    stage(80u); /* A32 entry; only valid if the retained journal is intact. */
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    status((int32_t)cpsr);
    if ((cpsr & 0x1ffu) != 0x1d3u || (sctlr & 5u) != 0 ||
        (uintptr_t)handoff != AHV_A32_DESCRIPTOR_BASE) {
        stage(84u);
        status(-1);
        return;
    }
    if (!ahv_fb_handoff_validate(handoff, AHV_A32_DESCRIPTOR_BASE)) {
        stage(84u);
        status(-2);
        return;
    }
    stage(81u);
    status(0);
    if (!ahv_fbcon_init(&console, (void *)(uintptr_t)handoff->framebuffer_base,
                        handoff->width, handoff->height, handoff->stride_bytes,
                        handoff->framebuffer_allocation_bytes, 4u,
                        0xffe8f4fau, 0xff091424u)) {
        stage(84u);
        status(-3);
        return;
    }
    ahv_fbcon_clear(&console);
    ahv_fbcon_write(&console,
                    " AARCH32 DISPLAY HANDOFF\n\n"
                    " SVC IRQ/FIQ MASKED\n\n"
                    " FRAME 01\n");
    __asm__ volatile("dsb sy" ::: "memory");
    stage(82u);
    status(1);
    ahv_fbcon_write(&console, "\n FRAME 02\n");
    __asm__ volatile("dsb sy" ::: "memory");
    stage(83u);
    status(2);
}
