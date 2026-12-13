/* SPDX-License-Identifier: MIT */
#ifndef AHV_WATCHDOG_DEADLINE_H
#define AHV_WATCHDOG_DEADLINE_H

#include <stdint.h>

#define AHV_WDOG_COUNTER_HZ UINT32_C(24000000)
#define AHV_WDOG_CUTOFF_SECONDS UINT32_C(164)
#define AHV_WDOG_CUTOFF_TICKS \
    ((uint64_t)AHV_WDOG_COUNTER_HZ * AHV_WDOG_CUTOFF_SECONDS)

typedef uintptr_t (*AhvWatchdogMapIo)(uintptr_t, uintptr_t);
typedef uintptr_t (*AhvWatchdogMapDevice)(uintptr_t, uintptr_t, uintptr_t,
                                         uint32_t);

typedef struct {
    uint32_t attempted;
    uint32_t ready;
    uint32_t counter_hz;
    uintptr_t mapping;
    volatile uint32_t *page;
    uint64_t started;
    uint64_t cutoff;
} AhvWatchdogDeadline;

/* Zero-initialized state, called before timer interrupts are enabled. An
 * attempt is permanent: neither failed nor successful setup can renew it.
 * The caller publishes page to its IRQ hook only after a memory barrier.
 * WDOG0 must already be armed; setup never changes watchdog registers. */
int ahv_watchdog_deadline_init(AhvWatchdogDeadline *state, uint64_t now,
                               uint32_t counter_hz, AhvWatchdogMapIo map_io,
                               AhvWatchdogMapDevice map_device);

/* Read-only eligibility check. now is raw CNTPCT, without XNU offsets.
 * This performs no mapping, allocation, logging, or watchdog reload. */
int ahv_watchdog_deadline_allows(const AhvWatchdogDeadline *state,
                                 uint64_t now, uint32_t counter_hz,
                                 uint32_t reboot_status);

#endif
