/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SENSOR_TRIAL_POLL_H
#define APPLEHV_SENSOR_TRIAL_POLL_H
#include "sensor_poll_native.h"

enum { AHV_SENSOR_TRIAL_MAX_ATTEMPTS=1800 };
/* ABI-v1: 176 pointer-free bytes; unchanged poll report at byte 40. Phase
 * uses AHV_DIAG_POLL_* values. operation_error retains the final startup or
 * sample/admission result; restoration errors are separate in cleanup_error.
 * A cached report never joins a parent callback. */
typedef struct {
    uint32_t abi_version,selected,mode,attempt_limit,phase,limit_reached;
    uint32_t stop_requested,busy;
    int32_t operation_error,cleanup_error;
    AhvSensorPollReport poll;
} AhvSensorTrialReport;

/* Explicit trial only, one selection per boot. CPU0, IRQs enabled. AAPCS:
 * maps/logger/mode in r0-r3, attempt_limit as the fifth stack argument. The
 * limit bounds raw diagnostic attempt logs, including data-not-ready. No
 * timer, reboot, watchdog, stock publication or additional I2C reads. Never
 * call raw/poll exports separately while the trial owns the session. */
int ahv_sensor_trial_start(AhvSensorMapIO,AhvSensorMapDevice,AhvSensorPrint,
                           uint32_t mode,uint32_t attempt_limit);
/* Parent calls from its existing delayed thread. -3 is retryable; zero means
 * a sample or a successful limit-triggered restore. A hard failure closes
 * admission and remains visible; the parent must stop/clean up explicitly.
 * Reaching the finite attempt limit restores hardware but leaves iOS running. */
int ahv_sensor_trial_tick(void);
/* Closes admission before bounded cleanup. Busy/error must block halt. A
 * racing in-flight adapter call returns BUSY even if the raw restore was
 * already clean; parent closes rearm, cancels and joins, then retries stop.
 * The module and callback state remain boot-resident throughout any retry. */
int ahv_sensor_trial_stop(void);
/* CPU0 cached atomic report, safe with IRQs masked. Failure leaves out
 * unchanged. Only zero stop plus a joined parent callback permits halt. */
int ahv_sensor_trial_report(AhvSensorTrialReport *out);
#endif
