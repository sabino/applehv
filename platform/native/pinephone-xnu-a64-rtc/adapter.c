/* SPDX-License-Identifier: MIT
 * Original native-calendar bootstrap for a private XNU platform experiment.
 * Its caller supplies mapping, calendar, panic and logging functions. The
 * private integration binds those functions; no Apple addresses live here.
 * This implements calendar reads only, not AppleARMRTC or time setting.
 */
#include <stdint.h>
#include "rtc.h"

typedef void (*CalendarInit)(void);
typedef void (*Fatal)(const char *format, ...);
typedef int (*Log)(const char *format, ...);

static struct {
    uintptr_t base;
    Fatal fatal;
} rtc_state __attribute__((section(".data"))) = {0, 0};

static uint32_t mmio_read(void *context, unsigned offset)
{
    return *(volatile uint32_t *)((uintptr_t)context + offset);
}

static __attribute__((noreturn)) void fail(const char *reason)
{
    if (rtc_state.fatal) {
        rtc_state.fatal("AppleHV A64 RTC: %s", reason);
    }
    for (;;) {
        __asm__ volatile("wfe");
    }
}

uint32_t a64_xnu_rtc_get_seconds(void)
{
    uint32_t seconds;
    if (!rtc_state.base || !a64_rtc_read_utc(mmio_read,
                                           (void *)rtc_state.base, &seconds)) {
        fail("invalid or unstable calendar registers");
    }
    return seconds;
}

void a64_xnu_rtc_bootstrap(A64RtcMapIo map, A64RtcMapDevice map_device,
                           CalendarInit initialize, Fatal fatal, Log log)
{
    rtc_state.fatal = fatal;
    if (!map || !map_device || !initialize || !fatal || !log) {
        fail("missing platform binding");
    }
    rtc_state.base = a64_rtc_map_device(map, map_device);
    if (!rtc_state.base) {
        fail("RTC Device mapping failed");
    }
    uint32_t seconds = a64_xnu_rtc_get_seconds();
    log("AppleHV A64 RTC: UTC seconds=%u\n", seconds);
    initialize();
    log("AppleHV A64 RTC: calendar initialized\n");
}
