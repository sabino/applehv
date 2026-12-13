/* SPDX-License-Identifier: MIT */
#include "watchdog_deadline.h"

#define TIMER_PAGE UINT32_C(0x01c20000)
#define PAGE_BYTES UINT32_C(0x1000)
#define WDOG_OFFSET UINT32_C(0xc00)
#define WDOG_CONFIG (0xb4u / 4u)
#define WDOG_MODE (0xb8u / 4u)

int ahv_watchdog_deadline_init(AhvWatchdogDeadline *state, uint64_t now,
                               uint32_t counter_hz, AhvWatchdogMapIo map_io,
                               AhvWatchdogMapDevice map_device)
{
    uintptr_t mapped;
    volatile uint32_t *page;
    if (!state || state->attempted) {
        return 0;
    }
    state->attempted = 1;
    state->ready = 0;
    state->page = 0;
    if (counter_hz != AHV_WDOG_COUNTER_HZ || !map_io || !map_device ||
        now > UINT64_MAX - AHV_WDOG_CUTOFF_TICKS) {
        return 0;
    }
    mapped = map_io(TIMER_PAGE, PAGE_BYTES);
    if (!mapped || (mapped & (PAGE_BYTES - 1u)) ||
        mapped > UINTPTR_MAX - PAGE_BYTES ||
        map_device(mapped, TIMER_PAGE, TIMER_PAGE + PAGE_BYTES, 3) !=
            mapped + PAGE_BYTES) {
        return 0;
    }
    page = (volatile uint32_t *)(mapped + WDOG_OFFSET);
    if (page[WDOG_CONFIG] != 1 || page[WDOG_MODE] != 0xb1) {
        return 0;
    }
    state->counter_hz = counter_hz;
    state->mapping = mapped;
    state->page = page;
    state->started = now;
    state->cutoff = now + AHV_WDOG_CUTOFF_TICKS;
    state->ready = 1;
    return 1;
}

int ahv_watchdog_deadline_allows(const AhvWatchdogDeadline *state,
                                 uint64_t now, uint32_t counter_hz,
                                 uint32_t reboot_status)
{
    if (!state || reboot_status == 2 || state->attempted != 1 ||
        state->ready != 1 || counter_hz != AHV_WDOG_COUNTER_HZ ||
        state->counter_hz != AHV_WDOG_COUNTER_HZ || !state->mapping ||
        (state->mapping & (PAGE_BYTES - 1u)) ||
        state->mapping > UINTPTR_MAX - PAGE_BYTES ||
        (uintptr_t)state->page != state->mapping + WDOG_OFFSET ||
        state->started > UINT64_MAX - AHV_WDOG_CUTOFF_TICKS ||
        state->cutoff != state->started + AHV_WDOG_CUTOFF_TICKS ||
        now < state->started || now >= state->cutoff) {
        return 0;
    }
    return state->page[WDOG_CONFIG] == 1 && state->page[WDOG_MODE] == 0xb1;
}
