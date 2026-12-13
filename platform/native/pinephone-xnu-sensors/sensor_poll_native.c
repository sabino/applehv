/* SPDX-License-Identifier: MIT */
/* Original explicit native raw-MPU stream. No Apple calls, timer or MMIO here. */
#include "sensor_poll_native.h"
#include <stddef.h>

_Static_assert(sizeof(AhvSensorPollReport)==136,"Poll report ABI");
_Static_assert(offsetof(AhvSensorPollReport,diagnostic)==64,"Diagnostic report offset");
_Static_assert(sizeof(AhvSensorDiagnosticReport)==72,"Original report ABI");
_Static_assert(sizeof(AhvAcceleration)==24,"Original acceleration ABI");
static AhvDiagnosticPoll poll;
static AhvSensorMapIO map_io;
static AhvSensorMapDevice map_device;
static AhvSensorPrint logger;
static uint32_t selected,mode;
static int entry_error;
static uint8_t busy,closing;

#ifdef AHV_SENSOR_POLL_HOST_TEST
extern uint32_t ahv_sensor_poll_test_mpidr(void);
extern uint32_t ahv_sensor_poll_test_psr(void);
extern uint32_t ahv_sensor_poll_test_hz(void);
extern uint64_t ahv_sensor_poll_test_counter(void);
extern uint32_t ahv_sensor_poll_test_enter(void);
extern void ahv_sensor_poll_test_leave(uint32_t);
static uint32_t mpidr(void) {return ahv_sensor_poll_test_mpidr();}
static uint32_t psr(void) {return ahv_sensor_poll_test_psr();}
static uint32_t frequency(void) {return ahv_sensor_poll_test_hz();}
static uint64_t counter(void *context)
{(void)context;return ahv_sensor_poll_test_counter();}
static uint32_t enter(void *context)
{(void)context;return ahv_sensor_poll_test_enter();}
static void leave(void *context,uint32_t token)
{(void)context;ahv_sensor_poll_test_leave(token);}
#else
static uint32_t mpidr(void)
{uint32_t value;__asm__ volatile("mrc p15, 0, %0, c0, c0, 5":"=r"(value));return value;}
static uint32_t psr(void)
{uint32_t value;__asm__ volatile("mrs %0, cpsr":"=r"(value));return value;}
static uint32_t frequency(void)
{uint32_t value;__asm__ volatile("mrc p15, 0, %0, c14, c0, 0":"=r"(value));return value;}
static uint64_t counter(void *context)
{
    uint32_t lo,hi;(void)context;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14":"=r"(lo),"=r"(hi));
    return ((uint64_t)hi<<32)|lo;
}
static uint32_t enter(void *context)
{
    uint32_t value;(void)context;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i":"=r"(value)::"memory");return value;
}
static void leave(void *context,uint32_t token)
{(void)context;__asm__ volatile("dsb sy\n\tmsr cpsr_c, %0"::"r"(token):"memory");}
#endif

static int open_diag(void *context,uint32_t requested_mode)
{(void)context;return ahv_sensor_diag_open(map_io,map_device,logger,requested_mode);}
static int sample_diag(void *context,AhvAcceleration *out)
{(void)context;return ahv_sensor_diag_sample(out);}
static int cleanup_diag(void *context)
{(void)context;return ahv_sensor_diag_cleanup();}
static int report_diag(void *context,AhvSensorDiagnosticReport *out)
{(void)context;return ahv_sensor_diag_report(out);}
static int context_guard(void)
{
    if(mpidr()&0xffffffu) return AHV_SENSOR_CONFLICT;
    if(psr()&0x80u) {
        uint32_t token=enter(0);entry_error=AHV_SENSOR_CONFLICT;leave(0,token);
        return AHV_SENSOR_CONFLICT;
    }
    return 0;
}
static void finished(void)
{uint32_t token=enter(0);busy=0;leave(0,token);}

int ahv_sensor_poll_start(AhvSensorMapIO mapper,AhvSensorMapDevice device,
                          AhvSensorPrint print,uint32_t requested_mode)
{
    if(!mapper || !device || !print || requested_mode>AHV_MPU_DIAG_TEMPORARY_WAKE)
        return AHV_SENSOR_INVALID;
    int rc=context_guard();if(rc) return rc;
    uint32_t token=enter(0);
    if(busy || selected || closing) {leave(0,token);return AHV_TWI1_BUSY;}
    selected=1;mode=requested_mode;busy=1;
    map_io=mapper;map_device=device;logger=print;entry_error=0;
    leave(0,token);
    if(frequency()!=24000000u) {
        token=enter(0);entry_error=AHV_SENSOR_CONFLICT;closing=1;leave(0,token);
        rc=AHV_SENSOR_CONFLICT;
    } else {
        AhvDiagnosticPollOps ops={0,enter,leave,counter,report_diag,open_diag,sample_diag,cleanup_diag};
        rc=ahv_diag_poll_start(&poll,&ops,requested_mode);
    }
    token=enter(0);
    if(rc) closing=1;
    else if(closing) rc=AHV_TWI1_BUSY;
    busy=0;leave(0,token);return rc;
}
int ahv_sensor_poll_tick(AhvAcceleration *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    int rc=context_guard();if(rc) return rc;
    uint32_t token=enter(0);
    if(busy) {leave(0,token);return AHV_TWI1_BUSY;}
    if(!selected || closing) {leave(0,token);return AHV_SENSOR_NOT_READY;}
    busy=1;entry_error=0;leave(0,token);
    AhvAcceleration sample={0};
    rc=ahv_diag_poll_tick(&poll,&sample);
    token=enter(0);
    if(!rc && closing) rc=AHV_TWI1_BUSY;
    else if(!rc) *out=sample;
    busy=0;leave(0,token);return rc;
}
int ahv_sensor_poll_stop(void)
{
    /* Even an IRQ-disabled CPU0 stop closes admission before rejecting the
     * cleanup context. A later valid call can retry the bounded restore. */
    if(mpidr()&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t token=enter(0);closing=1;leave(0,token);
    int rc=context_guard();if(rc) return rc;
    token=enter(0);
    if(busy) {leave(0,token);return AHV_TWI1_BUSY;}
    busy=1;entry_error=0;leave(0,token);
    rc=ahv_diag_poll_stop(&poll);
    if(!rc) {
        AhvSensorDiagnosticReport r;
        rc=ahv_sensor_diag_report(&r);
        if(!rc && (r.abi_version!=1 || r.mpu_pending || r.twi_pending ||
           r.stop_pending || r.cleanup_error ||
           (r.phase!=AHV_MPU_DIAG_EMPTY && r.phase!=AHV_MPU_DIAG_CLOSED)))
            rc=AHV_SENSOR_CONFLICT; /* never clean up a foreign raw session */
        token=enter(0);entry_error=rc;leave(0,token);
    }
    finished();return rc;
}
int ahv_sensor_poll_report(AhvSensorPollReport *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    if(mpidr()&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t token=enter(0);
    if(busy) {leave(0,token);return AHV_TWI1_BUSY;}
    busy=1;leave(0,token);
    AhvSensorPollReport r={0};
    int rc=ahv_sensor_diag_report(&r.diagnostic);
    if(rc) {finished();return rc;}
    token=enter(0);
    r.abi_version=1;r.selected=selected;r.mode=mode;r.phase=poll.phase;
    if(closing && poll.phase==AHV_DIAG_POLL_RUNNING) r.phase=AHV_DIAG_POLL_STOPPING;
    r.attempts=poll.attempts;r.samples=poll.samples;r.not_ready=poll.not_ready;
    r.owned=poll.owns;r.busy=poll.busy;r.stop_requested=closing || poll.stop_requested;
    r.operation_error=poll.operation_error;r.cleanup_error=poll.cleanup_error;
    r.entry_error=entry_error;r.last_attempt_lo=(uint32_t)poll.last_attempt_ticks;
    r.last_attempt_hi=(uint32_t)(poll.last_attempt_ticks>>32);
    *out=r;busy=0;leave(0,token);return 0;
}
