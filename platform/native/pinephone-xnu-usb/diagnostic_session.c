/* SPDX-License-Identifier: MIT */
/* Explicit trial callbacks only: the controller gate is released before
 * prepare(), and the original input worker owns polling/prepare/dump. */
#include "diagnostic_session.h"
#include "diagnostic_recovery.h"
#include "native_thread_capture.h"
#include "snapshot_periodic.h"
#include "native_snapshot.h"
#include "process_observer.h"
#include "native_bootstrap_observer.h"
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
#include "native_receive_capture.h"
static int receive_freeze_result=-1;
#endif
static int recovery_result=-1,bootstrap_release_result=-1,release_result=-1,log_result=-1;
static uint32_t prepared;
void ahv_diagnostic_session_poll(void) {ahv_periodic_poll();}
void ahv_diagnostic_session_prepare(void)
{
    if(prepared)return;
    prepared=1;ahv_periodic_freeze();
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    receive_freeze_result=ahv_receive_capture_freeze();
#endif
    /* No sleepable cleanup, VFS read or UART precedes independent expiry.
     * A failed admission leaves the outer finite pet lease as recovery;
     * skip sleepable diagnostics rather than assert an unarmed safety net. */
    recovery_result=ahv_diagnostic_recovery_prepare();
    const AhvDiagnosticRecoveryReport *r=ahv_diagnostic_recovery_report();
    if(recovery_result || !r || !r->armed || !r->inhibited)return;
    bootstrap_release_result=ahv_bootstrap_release();
    if(bootstrap_release_result)return;
    release_result=ahv_thread_capture_release();
    if(release_result)return;
    log_result=ahv_log_capture(AHV_LOG_CALLER_SLEEPABLE|AHV_LOG_RECOVERY_PREPARED);
}
void ahv_diagnostic_session_dump(AhvLogPrint log)
{
    if(!log)return;
    const AhvDiagnosticRecoveryReport *r=ahv_diagnostic_recovery_report();
    log("AHV_USB_DIAGNOSTIC_RECOVERY prepared=%u rc=%d bootstrap_release_rc=%d release_rc=%d log_rc=%d attempted=%u complete=%u guards=%u irq_before=%u page=%08x inhibit_issued=%u inhibited=%u expired=%u/%u published=%08x/%08x cfg=%08x/%08x mode=%08x/%08x reload=%u armed=%u pets=%u/%u error=%d\n",
        prepared,recovery_result,bootstrap_release_result,release_result,log_result,r->attempted,r->complete,
        r->guards_valid,r->irq_before,r->page,r->inhibit_issued,r->inhibited,
        r->expired_before,r->expired_after,r->published_before,r->published_after,
        r->cfg_before,r->cfg_after,r->mode_before,r->mode_after,r->reload_issued,
        r->armed,r->pets_before,r->pets_after,r->error);
    /* Own log first: a truncated UART suffix must not discard the priority
     * startup evidence. Every section carries its own completion markers. */
    ahv_log_dump(log);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    log("AHV_USB_RECV_FREEZE result=%d\n",receive_freeze_result);
    ahv_receive_capture_dump(log);
#endif
    ahv_periodic_dump(log);ahv_snapshot_dump(log);
    ahv_observer_dump_queries_until(log,8u);
    ahv_bootstrap_dump(log);
}
