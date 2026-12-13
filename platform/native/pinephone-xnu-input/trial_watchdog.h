/* SPDX-License-Identifier: MIT */
#ifndef AHV_TRIAL_WATCHDOG_H
#define AHV_TRIAL_WATCHDOG_H
#include <stdint.h>
#include <stddef.h>

typedef uintptr_t (*AhvTrialMapIo)(uintptr_t, uintptr_t);
typedef uintptr_t (*AhvTrialMapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
typedef struct {
    volatile uint32_t *page;
    uint32_t ready;
} AhvTrialWatchdog;

/* Admit an already armed trial watchdog through a checked Device mapping.
 * No arming, allocation in IRQ context, cutoff or PMIC operation occurs here. */
int ahv_trial_watchdog_prepare(AhvTrialWatchdog *, AhvTrialMapIo, AhvTrialMapDevice);
int ahv_trial_watchdog_allows(const AhvTrialWatchdog *);
#endif
