/* SPDX-License-Identifier: MIT */
/* Synthetic ABI/error/cache boundary; no phone, Apple code or bus. */
#include "native_sensor_trial.h"
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
static AhvSensorTrialReport cached;
static int start_rc,tick_rc,stop_rc,report_rc;
static unsigned starts,ticks,stops,reports;
static uintptr_t map(uintptr_t pa,uint32_t bytes)
{(void)pa;(void)bytes;return 0;}
static uintptr_t device(uintptr_t va,uintptr_t pa,uintptr_t end,uint32_t flags)
{(void)va;(void)pa;(void)end;(void)flags;return 0;}
static void print(const char *format,...) {(void)format;}
int ahv_sensor_trial_start(AhvSensorMapIO m,AhvSensorMapDevice d,AhvSensorPrint p,
                           uint32_t mode,uint32_t limit)
{
    assert(m==map && d==device && p==print);
    assert(mode==AHV_MPU_DIAG_TEMPORARY_WAKE && limit==100);++starts;
    return start_rc;
}
int ahv_sensor_trial_tick(void) {++ticks;return tick_rc;}
int ahv_sensor_trial_stop(void) {++stops;return stop_rc;}
int ahv_sensor_trial_report(AhvSensorTrialReport *out)
{++reports;if(report_rc)return report_rc;*out=cached;return 0;}
static void closed(void)
{
    memset(&cached,0,sizeof(cached));cached.abi_version=1;
    cached.phase=AHV_DIAG_POLL_CLOSED;cached.stop_requested=1;
    cached.poll.abi_version=1;cached.poll.phase=AHV_DIAG_POLL_CLOSED;
    cached.poll.stop_requested=1;cached.poll.diagnostic.abi_version=1;
    cached.poll.diagnostic.phase=AHV_MPU_DIAG_CLOSED;
}
static void abi(void)
{
    int (*run)(AhvSensorPrint,AhvSensorMapIO,AhvSensorMapDevice)=ahv_hardware_trial_run;
    const int errors[]={0,AHV_SENSOR_NOT_READY,AHV_TWI1_BUSY,AHV_TWI1_TIMEOUT,-83};
    for(unsigned i=0;i<sizeof(errors)/sizeof(errors[0]);++i) {
        start_rc=tick_rc=errors[i];assert(run(print,map,device)==errors[i]);
        assert(ahv_sensor_hardware_trial_poll()==errors[i]);
    }
    assert(starts==5 && ticks==5 && !stops && !reports);
}
static void acknowledgement(void)
{
    closed();assert(ahv_hardware_trial_clean_status()==AHV_SENSOR_NOT_READY && !reports);
    stop_rc=AHV_TWI1_BUSY;assert(ahv_hardware_trial_cleanup()==AHV_TWI1_BUSY);
    assert(ahv_hardware_trial_clean_status()==AHV_TWI1_BUSY && !reports);
    stop_rc=-83;assert(ahv_hardware_trial_cleanup()==-83);
    assert(ahv_hardware_trial_clean_status()==-83 && !reports);
    stop_rc=0;assert(!ahv_hardware_trial_cleanup() && !ahv_hardware_trial_clean_status());
    report_rc=AHV_SENSOR_CONFLICT;AhvSensorTrialReport before=cached;
    assert(ahv_hardware_trial_clean_status()==AHV_SENSOR_CONFLICT);
    assert(!memcmp(&cached,&before,sizeof(cached)));
    report_rc=0;assert(!ahv_hardware_trial_clean_status() && stops==3);
    /* A later failed stop cannot reuse a previous successful acknowledgement. */
    stop_rc=-84;assert(ahv_hardware_trial_cleanup()==-84);
    assert(ahv_hardware_trial_clean_status()==-84);
}
#define TRIAL(member) offsetof(AhvSensorTrialReport,member)
#define POLL(member) (TRIAL(poll)+offsetof(AhvSensorPollReport,member))
#define DIAG(member) (POLL(diagnostic)+offsetof(AhvSensorDiagnosticReport,member))
static void dirty_cached_state(void)
{
    closed();assert(!ahv_hardware_trial_cleanup());
    struct {size_t offset;int32_t value,result;} bad[]={
        {TRIAL(abi_version),0,AHV_SENSOR_VERIFY},{POLL(abi_version),2,AHV_SENSOR_VERIFY},
        {DIAG(abi_version),0,AHV_SENSOR_VERIFY},
        {TRIAL(busy),1,AHV_TWI1_BUSY},{POLL(busy),1,AHV_TWI1_BUSY},
        {POLL(owned),1,AHV_TWI1_BUSY},{DIAG(mpu_pending),1,AHV_TWI1_BUSY},
        {DIAG(twi_pending),1,AHV_TWI1_BUSY},{DIAG(stop_pending),1,AHV_TWI1_BUSY},
        {TRIAL(phase),AHV_DIAG_POLL_RUNNING,AHV_SENSOR_VERIFY},
        {POLL(phase),AHV_DIAG_POLL_STOPPING,AHV_SENSOR_VERIFY},
        {DIAG(phase),AHV_MPU_DIAG_EMPTY,AHV_SENSOR_VERIFY},
        {TRIAL(stop_requested),0,AHV_SENSOR_VERIFY},{POLL(stop_requested),0,AHV_SENSOR_VERIFY},
        {TRIAL(cleanup_error),-83,-83},{POLL(cleanup_error),-84,-84},
        {POLL(entry_error),-85,-85},{POLL(diagnostic_report_error),-86,-86},
        {DIAG(cleanup_error),-87,-87},{DIAG(twi_cleanup_error),-88,-88},
    };
    for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        closed();memcpy((unsigned char *)&cached+bad[i].offset,&bad[i].value,4);
        AhvSensorTrialReport before=cached;
        assert(ahv_hardware_trial_clean_status()==bad[i].result);
        assert(!memcmp(&cached,&before,sizeof(cached)));
    }
    closed();cached.operation_error=-77;cached.poll.operation_error=-78;
    cached.poll.diagnostic.operation_error=-79;cached.poll.diagnostic.twi_last_error=-80;
    AhvSensorTrialReport before=cached;
    assert(!ahv_hardware_trial_clean_status() && !memcmp(&cached,&before,sizeof(cached)));
}
int main(int argc,char **argv)
{
    assert(argc==2);
    if(!strcmp(argv[1],"abi"))abi();
    else if(!strcmp(argv[1],"acknowledgement"))acknowledgement();
    else if(!strcmp(argv[1],"dirty-cache"))dirty_cached_state();
    else assert(0);
    puts("SYNTHETIC_SENSOR_HARDWARE_TRIAL_PASS");return 0;
}
