/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_MPU_DIAGNOSTIC_H
#define APPLEHV_MPU_DIAGNOSTIC_H
#include "a64_twi1.h"
#include "mpu6050.h"

enum { AHV_MPU_DIAG_READ_ONLY, AHV_MPU_DIAG_TEMPORARY_WAKE };
enum { AHV_MPU_DIAG_EMPTY, AHV_MPU_DIAG_OPEN, AHV_MPU_DIAG_CLOSING,
       AHV_MPU_DIAG_CLOSED };
enum { AHV_MPU_DIAG_IDENTIFIED=1, AHV_MPU_DIAG_SLEEPING=2,
       AHV_MPU_DIAG_ACCEL_STANDBY=4, AHV_MPU_DIAG_UNSUPPORTED_CONFIG=8 };
typedef struct {
    AhvTwi1 twi;
    AhvMpu6050Session sensor;
    AhvMpu6050Snapshot snapshot;
    uint32_t mode,phase,flags,samples;
    int operation_error,cleanup_error;
} AhvMpuDiagnostic;

/* Caller serializes these operations, with a 24MHz monotonic counter.
 * TWI1 setup temporarily owns CCU/PIO
 * fields in both modes. READ_ONLY never writes MPU configuration; it can
 * report an identified sleeping sensor without inventing acceleration.
 * TEMPORARY_WAKE uses the existing reversible +/-2g MPU session. No PMIC,
 * HID, kext, timers or axis transforms. Probe/sample outputs are atomic. */
int ahv_mpu_diag_open(AhvMpuDiagnostic *,const AhvTwi1IO *,unsigned mode);
int ahv_mpu_diag_probe(AhvMpuDiagnostic *,AhvMpu6050Snapshot *);
int ahv_mpu_diag_sample(AhvMpuDiagnostic *,AhvAcceleration *);
/* Blocks further probe/sample before restoration. One bounded attempt:
 * quiesce our STOP -> MPU restore -> TWI restore. Any nonzero result must
 * block final halt; ownership remains available for explicit retry. */
int ahv_mpu_diag_cleanup(AhvMpuDiagnostic *);
#endif
