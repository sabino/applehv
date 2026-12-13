/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_SENSOR_POLL_NATIVE_H
#define APPLEHV_SENSOR_POLL_NATIVE_H
#include "diagnostic_poll.h"

/* ABI-v1: 136 bytes, all fields pointer-free, diagnostic at byte 64.
 * Counts describe helper attempts/valid samples; a stop can discard delivery
 * of an in-flight valid sample. Counter words are low then high. */
typedef struct {
    uint32_t abi_version,selected,mode,phase,attempts,samples,not_ready,owned;
    uint32_t busy,stop_requested;
    int32_t operation_error,cleanup_error,entry_error;
    uint32_t last_attempt_lo,last_attempt_hi;
    int32_t diagnostic_report_error;
    AhvSensorDiagnosticReport diagnostic;
} AhvSensorPollReport;

/* Explicit parent selection only. One session per boot; never call raw diag
 * exports separately while poll owns the session. CPU0 with IRQs enabled for
 * start/tick/stop. Start checks 24 MHz, then the existing exact-build diagnostic
 * guards before MMIO. No timer, auto start/reboot, watchdog or publication.
 * Parent owns callback scheduling/cancel/join and must stop before final halt. */
int ahv_sensor_poll_start(AhvSensorMapIO,AhvSensorMapDevice,AhvSensorPrint,uint32_t mode);
int ahv_sensor_poll_tick(AhvAcceleration *out);
/* Busy/error retains ownership and must block halt; retry explicitly. A raw
 * foreign session is left untouched and prevents a zero result too. */
int ahv_sensor_poll_stop(void);
/* CPU0 cached report only; safe with IRQs disabled. Busy/error leaves out
 * unchanged. Zero returns a complete 136-byte report, including current
 * diagnostic state. A report alone does not join a parent callback. */
int ahv_sensor_poll_report(AhvSensorPollReport *out);
#endif
