/* SPDX-License-Identifier: MIT */
/* Original finite trial adapter. Scheduling and callback join belong to the
 * parent; the existing native stream owns all hardware and restoration. */
#include "trial_poll.h"
#include <stddef.h>

_Static_assert(sizeof(AhvSensorTrialReport)==176,"Trial report ABI");
_Static_assert(offsetof(AhvSensorTrialReport,poll)==40,"Poll report offset");
static uint32_t selected,mode,attempt_limit,phase,limit_reached;
static uint8_t busy,closing;
static int operation_error,cleanup_error;
static AhvSensorPrint logger;

#ifdef AHV_SENSOR_TRIAL_HOST_TEST
extern uint32_t ahv_sensor_trial_test_mpidr(void);
extern uint32_t ahv_sensor_trial_test_psr(void);
extern uint32_t ahv_sensor_trial_test_enter(void);
extern void ahv_sensor_trial_test_leave(uint32_t);
static uint32_t mpidr(void) {return ahv_sensor_trial_test_mpidr();}
static uint32_t psr(void) {return ahv_sensor_trial_test_psr();}
static uint32_t enter(void) {return ahv_sensor_trial_test_enter();}
static void leave(uint32_t token) {ahv_sensor_trial_test_leave(token);}
#else
static uint32_t mpidr(void)
{uint32_t v;__asm__ volatile("mrc p15, 0, %0, c0, c0, 5":"=r"(v));return v;}
static uint32_t psr(void)
{uint32_t v;__asm__ volatile("mrs %0, cpsr":"=r"(v));return v;}
static uint32_t enter(void)
{uint32_t v;__asm__ volatile("mrs %0, cpsr\n\tcpsid i":"=r"(v)::"memory");return v;}
static void leave(uint32_t token)
{__asm__ volatile("dsb sy\n\tmsr cpsr_c, %0"::"r"(token):"memory");}
#endif
static int context_guard(void)
{return (mpidr()&0xffffffu) || (psr()&0x80u) ? AHV_SENSOR_CONFLICT : 0;}

int ahv_sensor_trial_start(AhvSensorMapIO mapper,AhvSensorMapDevice device,
                           AhvSensorPrint print,uint32_t requested_mode,
                           uint32_t limit)
{
    if(!mapper || !device || !print || requested_mode>AHV_MPU_DIAG_TEMPORARY_WAKE ||
       !limit || limit>AHV_SENSOR_TRIAL_MAX_ATTEMPTS) return AHV_SENSOR_INVALID;
    int rc=context_guard();if(rc) return rc;
    uint32_t token=enter();
    if(selected || busy || closing) {leave(token);return AHV_TWI1_BUSY;}
    selected=1;busy=1;mode=requested_mode;attempt_limit=limit;logger=print;
    phase=AHV_DIAG_POLL_STARTING;leave(token);
    rc=ahv_sensor_poll_start(mapper,device,print,requested_mode);
    token=enter();
    if(rc || closing) {
        closing=1;phase=AHV_DIAG_POLL_STOPPING;
        if(!rc) rc=AHV_TWI1_BUSY;
    } else phase=AHV_DIAG_POLL_RUNNING;
    leave(token);
    print("AHV_MPU_TRIAL_START mode=%u limit=%u rc=%d\n",requested_mode,limit,rc);
    token=enter();if(!rc && closing) rc=AHV_TWI1_BUSY;
    operation_error=rc;busy=0;leave(token);
    return rc;
}

int ahv_sensor_trial_tick(void)
{
    int rc=context_guard();if(rc) return rc;
    uint32_t token=enter();
    if(busy) {leave(token);return AHV_TWI1_BUSY;}
    if(!selected || closing || phase!=AHV_DIAG_POLL_RUNNING) {
        leave(token);return AHV_SENSOR_NOT_READY;
    }
    busy=1;leave(token);
    AhvAcceleration sample={0};
    rc=ahv_sensor_poll_tick(&sample); /* Existing diagnostic prints raw axes. */
    AhvSensorPollReport r;
    int report_rc=ahv_sensor_poll_report(&r);
    if(report_rc) rc=report_rc;
    else if(r.abi_version!=1 || r.diagnostic.abi_version!=1) rc=AHV_SENSOR_VERIFY;
    token=enter();
    if(!rc && closing) rc=AHV_TWI1_BUSY;
    operation_error=rc;
    if(rc && rc!=AHV_SENSOR_NOT_READY && rc!=AHV_TWI1_BUSY) {
        closing=1;phase=AHV_DIAG_POLL_STOPPING;
    }
    int reached=!report_rc && r.abi_version==1 && r.attempts>=attempt_limit;
    if(reached) {limit_reached=1;closing=1;phase=AHV_DIAG_POLL_STOPPING;}
    leave(token);
    if(reached) {
        int stopped=ahv_sensor_poll_stop();
        token=enter();cleanup_error=stopped;
        if(!stopped) phase=AHV_DIAG_POLL_CLOSED;
        leave(token);
        logger("AHV_MPU_TRIAL_LIMIT attempts=%u samples=%u ready_wait=%u cleanup=%d\n",
               r.attempts,r.samples,r.not_ready,stopped);
        if(stopped) rc=stopped;
    }
    token=enter();busy=0;leave(token);return rc;
}

int ahv_sensor_trial_stop(void)
{
    if(mpidr()&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t token=enter();closing=1;phase=AHV_DIAG_POLL_STOPPING;
    int racing=busy;
    if(!racing) busy=1;
    leave(token);
    /* Also close the native admission during an in-flight start/read/report.
     * A successful restore is still not acknowledgement of that outer call. */
    int rc=ahv_sensor_poll_stop();
    if(racing && !rc) rc=AHV_TWI1_BUSY;
    token=enter();cleanup_error=rc;
    if(!racing) {if(!rc) phase=AHV_DIAG_POLL_CLOSED;busy=0;}
    leave(token);return rc;
}

int ahv_sensor_trial_report(AhvSensorTrialReport *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    if(mpidr()&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t token=enter();
    if(busy) {leave(token);return AHV_TWI1_BUSY;}
    busy=1;leave(token);
    AhvSensorTrialReport r={0};
    int rc=ahv_sensor_poll_report(&r.poll);
    token=enter();
    if(!rc) {
        r.abi_version=1;r.selected=selected;r.mode=mode;r.attempt_limit=attempt_limit;
        r.phase=phase;r.limit_reached=limit_reached;r.stop_requested=closing;
        r.operation_error=operation_error;r.cleanup_error=cleanup_error;
        *out=r;
    }
    busy=0;leave(token);return rc;
}
