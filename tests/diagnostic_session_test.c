/* SPDX-License-Identifier: MIT */
#include "diagnostic_session.h"
#include "diagnostic_recovery.h"
#include "snapshot_periodic.h"
#include "native_snapshot.h"
#include "native_thread_capture.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static unsigned order,polls,recoveries,bootstrap_releases,releases,reads,dumps;
static int recover_rc,bootstrap_release_rc,release_rc,read_rc;
static AhvDiagnosticRecoveryReport recovery={.armed=1,.inhibited=1};
void ahv_periodic_poll(void) {++polls;}
void ahv_periodic_freeze(void) {assert(order==0);order=1;}
int ahv_diagnostic_recovery_prepare(void) {assert(order==1);order=2;++recoveries;return recover_rc;}
const AhvDiagnosticRecoveryReport *ahv_diagnostic_recovery_report(void) {return &recovery;}
int ahv_bootstrap_release(void) {assert(order==2);order=3;++bootstrap_releases;return bootstrap_release_rc;}
int ahv_thread_capture_release(void) {assert(order==3);order=4;++releases;return release_rc;}
int ahv_log_capture(uint32_t flags)
{assert(order==4 && flags==3 && recovery.armed && recovery.inhibited);order=5;++reads;return read_rc;}
void ahv_log_dump(AhvLogPrint log) {assert(log && dumps==0);++dumps;}
void ahv_periodic_dump(AhvLogPrint log) {assert(log && dumps==1);++dumps;}
void ahv_snapshot_dump(AhvSnapshotPrint log) {assert(log && dumps==2);++dumps;}
void ahv_observer_dump_queries_until(AhvLogPrint log,uint32_t cap)
{assert(log && dumps==3 && cap==8);++dumps;}
void ahv_bootstrap_dump(AhvBootstrapLogPrint log) {assert(log && dumps==4);++dumps;}
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
int ahv_receive_capture_freeze(void) {assert(order==1);return 0;}
void ahv_receive_capture_dump(AhvLogPrint log) {assert(log && dumps==1);}
#endif
static void logger(const char *format,...)
{
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    if(strstr(format,"AHV_USB_RECV_FREEZE")) {assert(dumps==1);return;}
#endif
    assert(order>=2 && !dumps);char line[1024];va_list args;va_start(args,format);
    int n=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(n>0 && n<(int)sizeof(line) && strstr(line,"AHV_USB_DIAGNOSTIC_RECOVERY"));
}
int main(int argc,char **argv)
{
    assert(argc==2);
    if(!strcmp(argv[1],"admission-error"))recover_rc=-3;
    else if(!strcmp(argv[1],"not-armed"))recovery.armed=0;
    else if(!strcmp(argv[1],"not-inhibited"))recovery.inhibited=0;
    else if(!strcmp(argv[1],"release-busy"))release_rc=-2;
    else if(!strcmp(argv[1],"bootstrap-release-busy"))bootstrap_release_rc=-2;
    else if(!strcmp(argv[1],"log-error"))read_rc=2;
    ahv_diagnostic_session_poll();assert(polls==1);
    ahv_diagnostic_session_prepare();ahv_diagnostic_session_prepare();
    assert(recoveries==1);
    assert(bootstrap_releases==(recover_rc || !recovery.armed || !recovery.inhibited?0u:1u));
    assert(releases==(recover_rc || !recovery.armed || !recovery.inhibited || bootstrap_release_rc?0u:1u));
    assert(reads==(recover_rc || !recovery.armed || !recovery.inhibited || bootstrap_release_rc || release_rc?0u:1u));
    ahv_diagnostic_session_dump(0);assert(!dumps);
    ahv_diagnostic_session_dump(logger);assert(dumps==5);
    puts("SYNTHETIC_DIAGNOSTIC_SESSION_PASS");return 0;
}
