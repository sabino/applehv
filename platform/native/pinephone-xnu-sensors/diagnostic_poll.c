/* SPDX-License-Identifier: MIT */
/* Original bounded raw-MPU poll coordinator. No timer, MMIO or Apple calls. */
#include "diagnostic_poll.h"

static int empty(const AhvSensorDiagnosticReport *r)
{
    return r->abi_version==1 && r->phase==AHV_MPU_DIAG_EMPTY &&
        !r->flags && !r->samples && !r->mpu_pending && !r->twi_pending &&
        !r->stop_pending && !r->operation_error && !r->cleanup_error;
}
static int clean(const AhvSensorDiagnosticReport *r)
{
    return r->abi_version==1 && r->phase==AHV_MPU_DIAG_CLOSED &&
        !r->mpu_pending && !r->twi_pending && !r->stop_pending && !r->cleanup_error;
}
static int operations(const AhvDiagnosticPollOps *o)
{
    return o && o->enter && o->leave && o->counter && o->report &&
        o->open && o->sample && o->cleanup;
}

int ahv_diag_poll_start(AhvDiagnosticPoll *s,const AhvDiagnosticPollOps *o,uint32_t mode)
{
    if(!s || !operations(o) || mode>AHV_MPU_DIAG_TEMPORARY_WAKE)
        return AHV_SENSOR_INVALID;
    uint32_t token=o->enter(o->context);
    if(s->phase || s->busy || s->owns) {
        o->leave(o->context,token);return AHV_TWI1_BUSY;
    }
    s->ops=*o;s->phase=AHV_DIAG_POLL_STARTING;s->busy=1;
    o->leave(o->context,token);
    AhvSensorDiagnosticReport r;
    int rc=o->report(o->context,&r);
    if(!rc && !empty(&r)) rc=AHV_SENSOR_CONFLICT;
    if(!rc) {
        token=o->enter(o->context);
        if(s->stop_requested) rc=AHV_TWI1_BUSY;
        else s->owns=1; /* before an open with possibly retained hardware */
        o->leave(o->context,token);
        if(!rc) {
            rc=o->open(o->context,mode);
            if(rc) {
                int report_rc=o->report(o->context,&r);
                token=o->enter(o->context);
                if(!report_rc && (empty(&r) || clean(&r))) s->owns=0;
                else s->cleanup_error=report_rc ? report_rc :
                    r.cleanup_error ? r.cleanup_error : AHV_SENSOR_VERIFY;
                o->leave(o->context,token);
            }
        }
    }
    /* Start the first 100 ms slot after open, retaining the MPU's own 20 ms
     * startup gate. No sleeping/spinning or additional diagnostic reads. */
    uint64_t began=rc ? 0 : o->counter(o->context);
    token=o->enter(o->context);
    s->operation_error=rc;
    if(!rc && !s->stop_requested) {
        s->last_attempt_ticks=began;s->phase=AHV_DIAG_POLL_RUNNING;
    } else {
        if(!rc) rc=AHV_TWI1_BUSY;
        s->stop_requested=1;
        s->phase=s->owns ? AHV_DIAG_POLL_STOPPING : AHV_DIAG_POLL_CLOSED;
        if(!s->owns) s->cleanup_error=0;
    }
    s->busy=0;o->leave(o->context,token);return rc;
}

int ahv_diag_poll_tick(AhvDiagnosticPoll *s,AhvAcceleration *out)
{
    if(!s || !out || !operations(&s->ops)) return AHV_SENSOR_INVALID;
    AhvDiagnosticPollOps *o=&s->ops;
    uint32_t token=o->enter(o->context);
    if(s->busy) {o->leave(o->context,token);return AHV_TWI1_BUSY;}
    if(s->phase!=AHV_DIAG_POLL_RUNNING || s->stop_requested) {
        o->leave(o->context,token);return AHV_SENSOR_NOT_READY;
    }
    uint64_t now=o->counter(o->context),elapsed=now-s->last_attempt_ticks;
    if(elapsed>=(UINT64_C(1)<<63)) {
        s->operation_error=AHV_SENSOR_CONFLICT;s->stop_requested=1;
        s->phase=AHV_DIAG_POLL_STOPPING;
        o->leave(o->context,token);return AHV_SENSOR_CONFLICT;
    }
    if(elapsed<AHV_DIAG_POLL_PERIOD_TICKS) {
        o->leave(o->context,token);return AHV_SENSOR_NOT_READY;
    }
    s->busy=1;s->last_attempt_ticks=now;++s->attempts;
    o->leave(o->context,token);
    AhvAcceleration sample={0};
    int rc=o->sample(o->context,&sample);
    token=o->enter(o->context);
    s->operation_error=rc;
    if(rc==AHV_SENSOR_NOT_READY) ++s->not_ready;
    else if(rc) {s->stop_requested=1;s->phase=AHV_DIAG_POLL_STOPPING;}
    if(s->stop_requested) {
        if(!rc) rc=AHV_TWI1_BUSY; /* discard a sample crossing stop */
    } else if(!rc) {++s->samples;*out=sample;}
    s->busy=0;o->leave(o->context,token);return rc;
}

int ahv_diag_poll_stop(AhvDiagnosticPoll *s)
{
    if(!s) return AHV_SENSOR_INVALID;
    if(!operations(&s->ops)) {
        if((s->phase!=AHV_DIAG_POLL_EMPTY && s->phase!=AHV_DIAG_POLL_CLOSED) ||
           s->busy || s->owns || s->cleanup_error) return AHV_SENSOR_INVALID;
        s->stop_requested=1;s->phase=AHV_DIAG_POLL_CLOSED;return 0;
    }
    AhvDiagnosticPollOps *o=&s->ops;
    uint32_t token=o->enter(o->context);
    s->stop_requested=1;s->phase=AHV_DIAG_POLL_STOPPING;
    if(s->busy) {
        s->cleanup_error=AHV_TWI1_BUSY;
        o->leave(o->context,token);return AHV_TWI1_BUSY;
    }
    if(!s->owns) {
        s->phase=AHV_DIAG_POLL_CLOSED;s->cleanup_error=0;
        o->leave(o->context,token);return 0;
    }
    s->busy=1;o->leave(o->context,token);
    int rc=o->cleanup(o->context);
    if(!rc) {
        AhvSensorDiagnosticReport r;
        rc=o->report(o->context,&r);
        if(!rc && !clean(&r)) rc=AHV_SENSOR_VERIFY;
    }
    token=o->enter(o->context);
    s->cleanup_error=rc;
    if(!rc) {s->owns=0;s->phase=AHV_DIAG_POLL_CLOSED;}
    s->busy=0;o->leave(o->context,token);return rc;
}
