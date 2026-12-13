/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_NATIVE_SENSOR_TRIAL_H
#define APPLEHV_NATIVE_SENSOR_TRIAL_H
#include "trial_poll.h"

/* Sensor-only original parent ABI. Explicit exact-7E18 trial selection and
 * full flat CRC before the first call belong to the parent. RUN deliberately
 * reorders Print/MapIO/MapDevice into the finite adapter's five-argument ABI,
 * selecting temporary wake and 100 attempts. No timer or stock provider.
 * CPU0, IRQs enabled; one session per boot, no raw/poll calls alongside it. */
int ahv_hardware_trial_run(AhvSensorPrint,AhvSensorMapIO,AhvSensorMapDevice);
int ahv_sensor_hardware_trial_poll(void);
/* Parent closes rearm and acknowledges admitted work before this bounded
 * stop. Nonzero retains the genuine cleanup error for explicit retry. Module,
 * mappings and callback state remain resident until whole-reset. */
int ahv_hardware_trial_cleanup(void);
/* CPU0 cached reports only, preserves IRQ mask, no bus reads/restoration.
 * Zero requires a successful explicit wrapper stop and CLOSED/no resources
 * at all three layers. Historical operation errors remain in those reports;
 * they are not restoration failures. This status does not join callbacks. */
int ahv_hardware_trial_clean_status(void);
#endif
