/* SPDX-License-Identifier: MIT */
/* Final 4A102 halt only. Bindings are supplied after full image/prefix checks.
 * BSD shutdown precedes this entry; the guarded M68 bridge joins camera/USB
 * cleanup before BSD starts. Drain can sleep.
 * RSB and panel mappings were established by the accepted input/display code.
 * No mapping allocation, voltage write or runtime watchdog is performed. */
#include <stdint.h>
#include "poweroff.h"

static uint32_t irq_state;
static volatile uint32_t *panel_pio, *power_rsb;
__attribute__((noinline)) uint32_t ahv_legacy_counter(void)
{
    uint32_t low, high;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(low), "=r"(high));
    return low;
}
#ifdef AHV_LEGACY_CAMERA_BOOT
extern volatile uint32_t ahv_legacy_bsd_phase;
_Noreturn void ahv_legacy_bsd_failed(void)
{
    ((void (*)(const char *, ...))(uintptr_t)AHV_LEGACY_PRINT)(
        "AppleHV 4A102 halt: pre-BSD cleanup rejected\n");
    /* Never force unmount or poweroff after a failed/foreign cleanup entry. */
    for (;;) __asm__ volatile("wfe");
}
#endif
static int drain(void *context)
{
    (void)context;
    return ((int (*)(void))(uintptr_t)AHV_LEGACY_DRAIN)();
}
static int read_pmic(void *context, uint8_t reg, uint8_t *value)
{
    (void)context;
    return ((int (*)(unsigned, unsigned, uint8_t *))(uintptr_t)
            AHV_LEGACY_RSB_BYTE)(0x8b, reg, value);
}
static int write_pmic(void *context, uint8_t reg, uint8_t value)
{
    (void)context;
    return ((int (*)(unsigned, unsigned, uint8_t *))(uintptr_t)
            AHV_LEGACY_RSB_BYTE)(0x4e, reg, &value);
}
static int backlight_off(void *context)
{
    (void)context;
    if (((panel_pio[0x900 / 4] >> 8) & 15u) != 1) return -1;
    panel_pio[0x90c / 4] &= ~(1u << 10);
    power_rsb[0x400 / 4] &= ~0x50u;
    __asm__ volatile("dsb sy" ::: "memory");
    return (panel_pio[0x90c / 4] & (1u << 10)) ||
           (power_rsb[0x400 / 4] & 0x50u) ? -1 : 0;
}
/* Keep interrupts enabled throughout the authoritative drain, then exclude
 * the existing battery poller during the bounded RSB read/write sequence. */
static int drained(void *context)
{
    int rc = drain(context);
    ((void (*)(const char *, ...))(uintptr_t)AHV_LEGACY_PRINT)(
        "AppleHV 4A102 halt: storage drain=%d\n", rc);
    if (!rc) __asm__ volatile("mrs %0, cpsr\n\tcpsid if"
                             : "=r"(irq_state) :: "memory");
    return rc;
}
_Noreturn void ahv_legacy_final_halt(void)
{
    uint32_t psr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(psr));
    panel_pio = *(volatile uint32_t *volatile *)(uintptr_t)AHV_LEGACY_PIO;
    power_rsb = *(volatile uint32_t *volatile *)(uintptr_t)AHV_LEGACY_RSB;
    AhvPoweroffResult result = {0};
    int rc = AHV_POWEROFF_ARGUMENT;
    if (!(psr & 0x80u) && panel_pio && power_rsb &&
#ifdef AHV_LEGACY_CAMERA_BOOT
            ahv_legacy_bsd_phase == 2 &&
#endif
            !((uintptr_t)panel_pio & 4095u) && !((uintptr_t)power_rsb & 3u)) {
        const AhvPoweroffIO io = {0, drained, read_pmic, write_pmic, backlight_off};
        rc = ahv_poweroff_request(&io, &result);
    }
    if (result.drained) __asm__ volatile("msr cpsr_c, %0" :: "r"(irq_state) : "memory");
    ((void (*)(const char *, ...))(uintptr_t)AHV_LEGACY_PRINT)(
        "AppleHV 4A102 halt: error=%d drained=%u requested=%u\n",
        rc, result.drained, result.requested);
    /* A completed write is only a request. Physical poweroff and clean
     * recovery must still be observed. No reset would prove poweroff. */
    __asm__ volatile("cpsid aif\n\tdsb sy" ::: "memory");
    if (!rc && result.requested) {
        uint32_t start = ahv_legacy_counter();
        /* 24 MHz board counter, one-second grace. The software cap also
         * terminates a stopped counter; this never arms a reset watchdog. */
        for (uint32_t attempts=0; attempts<50000000u; ++attempts)
            if ((uint32_t)(ahv_legacy_counter()-start)>=24000000u) break;
        ((void (*)(const char *, ...))(uintptr_t)AHV_LEGACY_PRINT)(
            "AppleHV 4A102 halt: poweroff did not complete\n");
    }
    for (;;) __asm__ volatile("wfe");
}
