/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SENSOR_DIAGNOSTIC_NATIVE_H
#define APPLEHV_SENSOR_DIAGNOSTIC_NATIVE_H
#include "sensor_native.h" /* original caller-supplied map/logger types only */
#include "mpu_diagnostic.h"

/* Version 1: 72 bytes, no pointers. Acceleration is the existing 24-byte
 * AAPCS structure: X/Y/Z at 0/4/8 and counter ticks at 16. Sensor axes only. */
typedef struct {
    uint32_t abi_version,mode,phase,flags,samples,mpu_pending,twi_pending;
    int32_t operation_error,cleanup_error,twi_last_error,twi_cleanup_error;
    uint32_t twi_stage,twi_status,twi_control,stop_pending;
    uint8_t snapshot[4],saved[3],expected[3],reserved[2];
} AhvSensorDiagnosticReport;

/* Alternative standalone module, never link/call alongside stock prepare.
 * Exact-hash parent-selected 7E18 only, CPU0 with IRQs enabled. Maps two
 * caller-owned 4KiB pages, kept for this boot. One session per boot. Mode 0
 * reads MPU configuration only; mode 1 explicitly owns temporary wake/range.
 * No kext loading, service factory/publication, allocations, timers or PMIC.
 * Calls are synchronous; busy/closing entry returns promptly. */
int ahv_sensor_diag_open(AhvSensorMapIO,AhvSensorMapDevice,AhvSensorPrint,
                         uint32_t mode);
int ahv_sensor_diag_probe(AhvMpu6050Snapshot *);
int ahv_sensor_diag_sample(AhvAcceleration *);
int ahv_sensor_diag_report(AhvSensorDiagnosticReport *);
/* Set closing before attempting ownership; nonzero must block halt.
 * Retry is explicit and bounded; never discard dirty state after failure. */
int ahv_sensor_diag_cleanup(void);
#endif
