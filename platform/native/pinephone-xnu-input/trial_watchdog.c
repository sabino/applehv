/* SPDX-License-Identifier: MIT */
#include "trial_watchdog.h"

int ahv_trial_watchdog_allows(const AhvTrialWatchdog *state)
{
    if (!state || state->ready != 1 || !state->page ||
        ((uintptr_t)state->page & 3u)) return 0;
    return (state->page[0xb4u / 4u] & 3u) == 1u &&
           (state->page[0xb8u / 4u] & 0xf1u) == 0xb1u;
}

int ahv_trial_watchdog_prepare(AhvTrialWatchdog *state, AhvTrialMapIo map,
                               AhvTrialMapDevice device)
{
    if (!state || !map || !device) return 0;
    if (state->ready) return ahv_trial_watchdog_allows(state);
    if (state->page) return 0;
    uintptr_t va = map(0x01c20000u, 0x1000u);
    if (!va || (va & 0xfffu) || va > UINTPTR_MAX - 0x1000u ||
        device(va, 0x01c20000u, 0x01c21000u, 3u) != va + 0x1000u) return 0;
    AhvTrialWatchdog candidate = {
        (volatile uint32_t *)(va + 0xc00u), 1u
    };
    if (!ahv_trial_watchdog_allows(&candidate)) return 0;
    state->page = candidate.page;
#ifndef AHV_TRIAL_WDOG_HOST_TEST
    __asm__ volatile("dsb sy" ::: "memory");
#endif
    state->ready = 1u;
    return 1;
}
