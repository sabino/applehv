/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_DIAGNOSTIC_POLL_H
#define APPLEHV_DIAGNOSTIC_POLL_H
#include "sensor_diagnostic_native.h"

enum { AHV_DIAG_POLL_EMPTY,AHV_DIAG_POLL_STARTING,AHV_DIAG_POLL_RUNNING,
       AHV_DIAG_POLL_STOPPING,AHV_DIAG_POLL_CLOSED };
#define AHV_DIAG_POLL_PERIOD_TICKS UINT64_C(2400000) /* 100 ms at 24 MHz */
typedef struct {
    void *context;
    uint32_t (*enter)(void *);
    void (*leave)(void *,uint32_t);
    uint64_t (*counter)(void *);
    int (*report)(void *,AhvSensorDiagnosticReport *);
    int (*open)(void *,uint32_t mode);
    int (*sample)(void *,AhvAcceleration *);
    int (*cleanup)(void *);
} AhvDiagnosticPollOps;
typedef struct {
    AhvDiagnosticPollOps ops;
    uint64_t last_attempt_ticks;
    uint32_t phase,attempts,samples,not_ready;
    int operation_error,cleanup_error;
    uint8_t busy,owns,stop_requested;
} AhvDiagnosticPoll;

/* Private portable helper, selected only by an explicit diagnostic-poll build.
 * Zero-initialize once per boot; callbacks belong exclusively to this helper.
 * enter/leave serialize metadata only. All diagnostic callbacks run after
 * leave, in the caller's CPU0/IRQ-enabled context. counter is monotonic 24 MHz
 * (wrap allowed). start checks report ABI-v1 EMPTY before claiming a session.
 * The parent owns timer scheduling/cancel/join, IRQ context, UART output and
 * state/callback lifetime. This helper creates no timer and publishes no HID.
 * Never reset/free its state until stop succeeds AND parent callbacks are
 * quiescent. Never call the diagnostic separately while owns is set. */
int ahv_diag_poll_start(AhvDiagnosticPoll *,const AhvDiagnosticPollOps *,uint32_t mode);
/* At most one sample attempt per 100 ms; no catch-up burst. NOT_READY is
 * retryable both before the next slot and when the MPU has no fresh sample.
 * Only success updates out. A hard error closes sampling, retaining cleanup. */
int ahv_diag_poll_tick(AhvDiagnosticPoll *,AhvAcceleration *out);
/* Closes sampling first. Busy/incomplete/failed cleanup stays owned for retry.
 * Zero requires ABI-v1 CLOSED, zero MPU/TWI/STOP pending and zero cleanup error.
 * Parent shutdown must require this result; cancellation alone is insufficient. */
int ahv_diag_poll_stop(AhvDiagnosticPoll *);
#endif
