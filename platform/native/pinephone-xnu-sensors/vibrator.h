/* SPDX-License-Identifier: MIT */
#ifndef AHV_VIBRATOR_H
#define AHV_VIBRATOR_H
#include "sensor_bus.h"

typedef struct {
    void *context;
    int (*read_level)(void *, uint8_t *);
    int (*write_level)(void *, uint8_t);
} AhvVibratorIO;

typedef struct {
    uint64_t started_ticks, duration_ticks;
    uint8_t pending_off;
    int cleanup_error;
} AhvVibratorPulse;

/* The backend owns only PD2, has verified its supply is already on, and
 * preserves other GPIO fields. Reject an already-high pin or overlapping
 * pulse. These helpers never program a PMIC or extend a running pulse. */
int ahv_vibrator_start(const AhvVibratorIO *, AhvVibratorPulse *,
                         uint64_t now, uint64_t ticks_per_ms, uint32_t ms);
int ahv_vibrator_poll(const AhvVibratorIO *, AhvVibratorPulse *, uint64_t now);
int ahv_vibrator_stop(const AhvVibratorIO *, AhvVibratorPulse *);
#endif
