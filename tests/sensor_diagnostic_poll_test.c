/* SPDX-License-Identifier: MIT */
/* Original callback/counter fixture, no hardware or Apple inputs. */
#include "diagnostic_poll.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    AhvDiagnosticPoll *poll;
    AhvSensorDiagnosticReport report;
    uint64_t now,sample_cost;
    unsigned depth,enters,leaves,reports,opens,sample_calls,cleanups,counters,mode;
    unsigned fail_report,empty_open_failure,retain_on_cleanup;
    unsigned stop_in_report,stop_in_open,stop_in_sample,stop_in_cleanup,nested_tick;
    int open_error,sample_error,cleanup_error;
} Model;
static uint32_t enter(void *context)
{
    Model *m=context;assert(!m->depth);m->depth=1;++m->enters;return 0x91;
}
static void leave(void *context,uint32_t token)
{
    Model *m=context;assert(m->depth==1 && token==0x91);
    m->depth=0;++m->leaves;
}
static uint64_t counter(void *context)
{Model *m=context;assert(m->depth<=1);++m->counters;return m->now;}
static int report(void *context,AhvSensorDiagnosticReport *out)
{
    Model *m=context;assert(!m->depth);++m->reports;
    if(m->stop_in_report) {
        m->stop_in_report=0;assert(ahv_diag_poll_stop(m->poll)==AHV_TWI1_BUSY);
    }
    if(m->reports==m->fail_report) return -84;
    *out=m->report;return 0;
}
static int open_diag(void *context,uint32_t mode)
{
    Model *m=context;assert(!m->depth);++m->opens;m->mode=mode;
    if(m->stop_in_open) assert(ahv_diag_poll_stop(m->poll)==AHV_TWI1_BUSY);
    if(m->empty_open_failure) return m->open_error;
    m->report.phase=m->open_error?AHV_MPU_DIAG_CLOSING:AHV_MPU_DIAG_OPEN;
    m->report.mpu_pending=3;m->report.twi_pending=31;
    m->report.cleanup_error=m->cleanup_error;return m->open_error;
}
static int sample_diag(void *context,AhvAcceleration *out)
{
    Model *m=context;assert(!m->depth && m->report.phase==AHV_MPU_DIAG_OPEN);
    ++m->sample_calls;
    if(m->nested_tick) {
        AhvAcceleration ignored;
        assert(ahv_diag_poll_tick(m->poll,&ignored)==AHV_TWI1_BUSY);
    }
    if(m->stop_in_sample) assert(ahv_diag_poll_stop(m->poll)==AHV_TWI1_BUSY);
    /* Write even on error to prove the coordinator protects the caller. */
    out->x=888;out->y=-2160;out->z=57504;out->timestamp_ticks=m->now;
    m->now+=m->sample_cost;m->report.operation_error=m->sample_error;
    if(m->sample_error && m->sample_error!=AHV_SENSOR_NOT_READY)
        m->report.phase=AHV_MPU_DIAG_CLOSING;
    return m->sample_error;
}
static int cleanup_diag(void *context)
{
    Model *m=context;assert(!m->depth);++m->cleanups;
    if(m->stop_in_cleanup) {
        AhvAcceleration ignored;
        assert(ahv_diag_poll_tick(m->poll,&ignored)==AHV_TWI1_BUSY);
        assert(ahv_diag_poll_stop(m->poll)==AHV_TWI1_BUSY);
    }
    m->report.cleanup_error=m->cleanup_error;
    if(!m->cleanup_error && !m->retain_on_cleanup) {
        m->report.phase=AHV_MPU_DIAG_CLOSED;m->report.mpu_pending=0;
        m->report.twi_pending=0;m->report.stop_pending=0;
    }
    return m->cleanup_error;
}
static AhvDiagnosticPollOps init(Model *m,AhvDiagnosticPoll *poll)
{
    memset(m,0,sizeof(*m));memset(poll,0,sizeof(*poll));m->poll=poll;
    m->report.abi_version=1;
    AhvDiagnosticPollOps ops={m,enter,leave,counter,report,open_diag,sample_diag,cleanup_diag};
    return ops;
}
static void balanced(Model *m) {assert(!m->depth && m->enters==m->leaves);}
static void startup_and_foreign_owner(void)
{
    Model m;AhvDiagnosticPoll s;AhvDiagnosticPollOps ops=init(&m,&s);
    assert(ahv_diag_poll_start(&s,&ops,2)==AHV_SENSOR_INVALID && !m.opens);
    AhvDiagnosticPollOps bad=ops;bad.cleanup=0;
    assert(ahv_diag_poll_start(&s,&bad,1)==AHV_SENSOR_INVALID && !m.reports);
    m.report.phase=AHV_MPU_DIAG_OPEN;m.report.twi_pending=31;
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_SENSOR_CONFLICT && !m.opens && !s.owns);
    assert(ahv_diag_poll_stop(&s)==0 && !m.cleanups);balanced(&m);
    ops=init(&m,&s);m.report.abi_version=2;
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_SENSOR_CONFLICT && !m.opens);
    ops=init(&m,&s);m.fail_report=1;
    assert(ahv_diag_poll_start(&s,&ops,1)==-84 && !m.opens && !s.owns);
    assert(ahv_diag_poll_stop(&s)==0 && !m.cleanups);balanced(&m);
    ops=init(&m,&s);m.open_error=AHV_TWI1_BUSY;m.empty_open_failure=1;
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY && !s.owns);
    assert(ahv_diag_poll_stop(&s)==0 && !m.cleanups);balanced(&m);
    ops=init(&m,&s);assert(ahv_diag_poll_start(&s,&ops,0)==0 && m.mode==0);
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY && m.opens==1);
    assert(ahv_diag_poll_stop(&s)==0 && !s.owns && m.cleanups==1);
    assert(ahv_diag_poll_stop(&s)==0 && m.cleanups==1);
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY);balanced(&m);
    ops=init(&m,&s);assert(ahv_diag_poll_stop(&s)==0);
    assert(ahv_diag_poll_stop(&s)==0 && !m.cleanups);
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY);balanced(&m);
}
static void cadence_retry_and_missed_slots(void)
{
    Model m;AhvDiagnosticPoll s;AhvDiagnosticPollOps ops=init(&m,&s);
    assert(ahv_diag_poll_start(&s,&ops,1)==0 && m.mode==1 && s.owns);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    for(unsigned i=0;i<8;++i) assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY);
    assert(!m.sample_calls && !memcmp(&out,&original,sizeof(out)));
    m.now=AHV_DIAG_POLL_PERIOD_TICKS-1;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY && !m.sample_calls);
    ++m.now;m.sample_cost=240000;
    assert(ahv_diag_poll_tick(&s,&out)==0 && m.sample_calls==1 && s.samples==1);
    assert(out.x==888 && out.y==-2160 && out.z==57504 &&
           out.timestamp_ticks==AHV_DIAG_POLL_PERIOD_TICKS);
    original=out;m.sample_error=AHV_SENSOR_NOT_READY;
    m.now=2*AHV_DIAG_POLL_PERIOD_TICKS;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY);
    assert(s.attempts==2 && s.not_ready==1 && s.samples==1 && s.owns);
    assert(s.phase==AHV_DIAG_POLL_RUNNING && !memcmp(&out,&original,sizeof(out)));
    m.sample_error=0;m.now=39*AHV_DIAG_POLL_PERIOD_TICKS;
    assert(ahv_diag_poll_tick(&s,&out)==0 && s.attempts==3 && s.samples==2);
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY && s.attempts==3);
    m.now=40*AHV_DIAG_POLL_PERIOD_TICKS;
    assert(ahv_diag_poll_tick(&s,&out)==0 && s.attempts==4);
    assert(ahv_diag_poll_stop(&s)==0 && !s.owns);
    unsigned calls=m.sample_calls,counters=m.counters;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY);
    assert(m.sample_calls==calls && m.counters==counters);balanced(&m);
}
static void wrap_backward_and_fault_cleanup(void)
{
    Model m;AhvDiagnosticPoll s;AhvDiagnosticPollOps ops=init(&m,&s);
    m.now=UINT64_MAX-AHV_DIAG_POLL_PERIOD_TICKS/2;
    assert(ahv_diag_poll_start(&s,&ops,1)==0);
    m.now+=AHV_DIAG_POLL_PERIOD_TICKS;
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));
    assert(ahv_diag_poll_tick(&s,&out)==0 && s.samples==1);
    AhvAcceleration original=out;--m.now;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_CONFLICT && s.owns);
    assert(s.phase==AHV_DIAG_POLL_STOPPING && !memcmp(&out,&original,sizeof(out)));
    assert(ahv_diag_poll_stop(&s)==0 && s.operation_error==AHV_SENSOR_CONFLICT);balanced(&m);
    ops=init(&m,&s);m.open_error=-82;m.cleanup_error=-83;
    assert(ahv_diag_poll_start(&s,&ops,1)==-82 && s.owns && s.cleanup_error==-83);
    assert(!m.cleanups && ahv_diag_poll_stop(&s)==-83 && s.owns);
    assert(s.operation_error==-82 && s.phase==AHV_DIAG_POLL_STOPPING);
    m.cleanup_error=0;assert(ahv_diag_poll_stop(&s)==0 && !s.owns);
    assert(s.operation_error==-82);balanced(&m);
    ops=init(&m,&s);m.open_error=-82;m.fail_report=2;
    assert(ahv_diag_poll_start(&s,&ops,1)==-82 && s.owns && s.cleanup_error==-84);
    assert(ahv_diag_poll_stop(&s)==0);balanced(&m);
    ops=init(&m,&s);assert(ahv_diag_poll_start(&s,&ops,1)==0);
    m.sample_error=-81;m.now=AHV_DIAG_POLL_PERIOD_TICKS;
    memset(&out,0xa5,sizeof(out));original=out;
    assert(ahv_diag_poll_tick(&s,&out)==-81 && !memcmp(&out,&original,sizeof(out)));
    assert(s.operation_error==-81 && s.phase==AHV_DIAG_POLL_STOPPING && s.owns);
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY && m.sample_calls==1);
    m.retain_on_cleanup=1;
    assert(ahv_diag_poll_stop(&s)==AHV_SENSOR_VERIFY && s.owns && s.operation_error==-81);
    m.retain_on_cleanup=0;m.fail_report=m.reports+1;
    assert(ahv_diag_poll_stop(&s)==-84 && s.owns);
    m.fail_report=0;assert(ahv_diag_poll_stop(&s)==0 && !s.owns);
    assert(s.operation_error==-81);balanced(&m);
}
static void reentrant_stop_and_no_late_sample(void)
{
    Model m;AhvDiagnosticPoll s;AhvDiagnosticPollOps ops=init(&m,&s);
    m.stop_in_report=1;
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY && !m.opens && !s.owns);
    assert(ahv_diag_poll_stop(&s)==0 && !m.cleanups);balanced(&m);
    ops=init(&m,&s);m.stop_in_open=1;
    assert(ahv_diag_poll_start(&s,&ops,1)==AHV_TWI1_BUSY && s.owns);
    assert(s.phase==AHV_DIAG_POLL_STOPPING && s.operation_error==0);
    assert(ahv_diag_poll_stop(&s)==0);balanced(&m);
    ops=init(&m,&s);assert(ahv_diag_poll_start(&s,&ops,1)==0);
    m.nested_tick=1;m.stop_in_sample=1;m.now=AHV_DIAG_POLL_PERIOD_TICKS;
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_TWI1_BUSY);
    assert(!memcmp(&out,&original,sizeof(out)) && !s.samples && s.attempts==1 && s.owns);
    assert(s.phase==AHV_DIAG_POLL_STOPPING && s.cleanup_error==AHV_TWI1_BUSY);
    m.now+=AHV_DIAG_POLL_PERIOD_TICKS;
    assert(ahv_diag_poll_tick(&s,&out)==AHV_SENSOR_NOT_READY && m.sample_calls==1);
    m.stop_in_cleanup=1;
    assert(ahv_diag_poll_stop(&s)==0 && !s.owns && !s.cleanup_error);
    assert(ahv_diag_poll_stop(&s)==0 && m.cleanups==1);balanced(&m);
}
int main(void)
{
    startup_and_foreign_owner();cadence_retry_and_missed_slots();
    wrap_backward_and_fault_cleanup();reentrant_stop_and_no_late_sample();
    puts("SYNTHETIC_DIAGNOSTIC_POLL_PASS");return 0;
}
