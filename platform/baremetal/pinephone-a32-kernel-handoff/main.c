/* SPDX-License-Identifier: MIT
 * Original validated display-to-kernel handoff. Addresses are supplied by
 * the private, hash-reviewed build plan; no firmware bytes live here.
 */
#include "handoff.h"
#include "framebuffer_console.h"
#include <stdint.h>
#ifndef KERNEL_ENTRY_PHYS
#error KERNEL_ENTRY_PHYS must be supplied
#endif
#ifndef BOOTARGS_PHYS
#error BOOTARGS_PHYS must be supplied
#endif
static void record(uint32_t kind, uint32_t value)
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
extern void a32_kernel_enter(uint32_t bootargs, uint32_t entry)
    __attribute__((noreturn));
void a32_display_main(const AhvFbHandoff *handoff)
{
    uint32_t cpsr, sctlr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    __asm__ volatile("mrc p15, 0, %0, c1, c0, 0" : "=r"(sctlr));
    if ((cpsr & 0x1ffu) != 0x1d3u || (sctlr & 5u) ||
        (uintptr_t)handoff != AHV_A32_DESCRIPTOR_BASE ||
        !ahv_fb_handoff_validate(handoff, AHV_A32_DESCRIPTOR_BASE)) {
        record(1, 104); record(3, 1); return;
    }
    volatile const uint32_t *args = (const uint32_t *)BOOTARGS_PHYS;
    if (args[0] != 0x00040001 || args[1] != 0xc0000000 ||
        args[2] != 0x50000000 || args[3] != 0x07400000 ||
        args[5] != handoff->framebuffer_base || args[6] != 0 ||
        args[7] != handoff->stride_bytes || args[8] != handoff->width ||
        args[9] != handoff->height || args[10] != 32) {
        record(1, 104); record(3, 2); return;
    }
    AhvFbConsole console;
    if (!ahv_fbcon_init(&console, (void *)(uintptr_t)handoff->framebuffer_base,
                       handoff->width, handoff->height, handoff->stride_bytes,
                       handoff->framebuffer_allocation_bytes, 4,
                       0xffe8f4fa, 0xff091424)) {
        record(1, 104); record(3, 3); return;
    }
    ahv_fbcon_clear(&console);
    ahv_fbcon_write(&console, " AARCH32 KERNEL HANDOFF\n\n ENTERING XNU\n");
    __asm__ volatile("dsb sy" ::: "memory");
    record(1, 100);
    record(3, KERNEL_ENTRY_PHYS & 0xffff);
    record(3, KERNEL_ENTRY_PHYS >> 16);
    record(3, BOOTARGS_PHYS & 0xffff);
    record(3, BOOTARGS_PHYS >> 16);
    a32_kernel_enter(BOOTARGS_PHYS, KERNEL_ENTRY_PHYS);
}
