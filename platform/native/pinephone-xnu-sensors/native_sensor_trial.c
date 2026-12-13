/* SPDX-License-Identifier: MIT */
/* Original finite raw-sampling parent adapter. No Apple calls or MMIO here. */
#include "native_sensor_trial.h"
#include <stddef.h>

_Static_assert(sizeof(AhvSensorTrialReport)==176,"Trial report ABI");
_Static_assert(offsetof(AhvSensorTrialReport,poll)==40,"Poll report offset");
_Static_assert(sizeof(AhvSensorPollReport)==136,"Poll report ABI");
_Static_assert(offsetof(AhvSensorPollReport,diagnostic)==64,"Diagnostic offset");
_Static_assert(sizeof(AhvSensorDiagnosticReport)==72,"Diagnostic report ABI");
/* The parent's admission count serializes RUN/POLL/CLEANUP and stays held
 * through rearm. This word records stop acknowledgement, never joins work. */
static int stop_result=AHV_SENSOR_NOT_READY;

int ahv_hardware_trial_run(AhvSensorPrint print,AhvSensorMapIO map,
                           AhvSensorMapDevice device)
{
    return ahv_sensor_trial_start(map,device,print,
                                  AHV_MPU_DIAG_TEMPORARY_WAKE,100);
}
int ahv_sensor_hardware_trial_poll(void)
{return ahv_sensor_trial_tick();}
int ahv_hardware_trial_cleanup(void)
{stop_result=ahv_sensor_trial_stop();return stop_result;}

int ahv_hardware_trial_clean_status(void)
{
    if(stop_result) return stop_result;
    AhvSensorTrialReport r;
    int rc=ahv_sensor_trial_report(&r);
    if(rc) return rc;
    const AhvSensorPollReport *p=&r.poll;
    const AhvSensorDiagnosticReport *d=&p->diagnostic;
    if(r.abi_version!=1 || p->abi_version!=1 || d->abi_version!=1)
        return AHV_SENSOR_VERIFY;
    if(r.cleanup_error) return r.cleanup_error;
    if(p->cleanup_error) return p->cleanup_error;
    if(p->entry_error) return p->entry_error;
    if(p->diagnostic_report_error) return p->diagnostic_report_error;
    if(d->cleanup_error) return d->cleanup_error;
    if(d->twi_cleanup_error) return d->twi_cleanup_error;
    if(r.busy || p->busy || p->owned || d->mpu_pending || d->twi_pending ||
       d->stop_pending) return AHV_TWI1_BUSY;
    if(r.phase!=AHV_DIAG_POLL_CLOSED || !r.stop_requested ||
       p->phase!=AHV_DIAG_POLL_CLOSED || !p->stop_requested ||
       d->phase!=AHV_MPU_DIAG_CLOSED) return AHV_SENSOR_VERIFY;
    return 0;
}
