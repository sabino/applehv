/* SPDX-License-Identifier: MIT */
/* Original bounded GPIO pulse lifecycle; PinePhone PD2 polarity/supply facts
 * come from its pinned upstream DTS. Native and stock audio endpoints remain
 * uninstalled, so this cannot itself activate a hardware motor. */
#include "vibrator.h"
#include <limits.h>

int ahv_vibrator_stop(const AhvVibratorIO *io, AhvVibratorPulse *p)
{
    if (!io || !io->read_level || !io->write_level || !p)
        return AHV_SENSOR_INVALID;
    if (!p->pending_off) return 0;
    int err = io->write_level(io->context, 0);
    uint8_t level = 2;
    int check = io->read_level(io->context, &level);
    if (!check && level == 0) p->pending_off = 0;
    else if (!err) err = check ? check : AHV_SENSOR_VERIFY;
    p->cleanup_error = err;
    return err;
}

int ahv_vibrator_start(const AhvVibratorIO *io, AhvVibratorPulse *p,
                         uint64_t now, uint64_t ticks_per_ms, uint32_t ms)
{
    if (!io || !io->read_level || !io->write_level || !p || !ticks_per_ms ||
        ticks_per_ms > UINT32_MAX || !ms || ms > 1000)
        return AHV_SENSOR_INVALID;
    if (p->pending_off) return AHV_SENSOR_CONFLICT;
    uint8_t level = 2;
    int err = io->read_level(io->context, &level);
    if (err) return err;
    if (level != 0) return AHV_SENSOR_CONFLICT;
    /* Claim cleanup before the write, including a partially completed one. */
    p->pending_off = 1;
    p->cleanup_error = 0;
    err = io->write_level(io->context, 1);
    if (!err) err = io->read_level(io->context, &level);
    if (!err && level != 1) err = AHV_SENSOR_VERIFY;
    if (err) {
        (void)ahv_vibrator_stop(io, p);
        return err;
    }
    p->started_ticks = now;
    p->duration_ticks = ticks_per_ms * ms;
    return 0;
}

int ahv_vibrator_poll(const AhvVibratorIO *io, AhvVibratorPulse *p, uint64_t now)
{
    if (!io || !io->read_level || !io->write_level || !p)
        return AHV_SENSOR_INVALID;
    if (!p->pending_off) return 0;
    if (now - p->started_ticks < p->duration_ticks) return AHV_SENSOR_NOT_READY;
    return ahv_vibrator_stop(io, p);
}
