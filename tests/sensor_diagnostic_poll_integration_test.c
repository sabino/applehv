/* SPDX-License-Identifier: MIT */
/* Reuse only our original synthetic MMIO fixture, then exercise real original
 * poll/diagnostic/TWI/MPU code together. No phone or firmware inputs. */
#define main diagnostic_fixture_unused_main
#include "sensor_diagnostic_test.c"
#undef main
#include "diagnostic_poll.h"

typedef struct { Model io;AhvMpuDiagnostic diagnostic; } Integration;
static uint32_t poll_enter(void *context)
{Integration *c=context;return enter(&c->io);}
static void poll_leave(void *context,uint32_t token)
{Integration *c=context;leave(&c->io,token);}
static uint64_t poll_counter(void *context)
{Integration *c=context;return counter(&c->io);}
static int poll_open(void *context,uint32_t mode)
{
    Integration *c=context;assert(!c->io.depth);AhvTwi1IO transport=io(&c->io);
    return ahv_mpu_diag_open(&c->diagnostic,&transport,mode);
}
static int poll_sample(void *context,AhvAcceleration *out)
{Integration *c=context;assert(!c->io.depth);return ahv_mpu_diag_sample(&c->diagnostic,out);}
static int poll_cleanup(void *context)
{Integration *c=context;assert(!c->io.depth);return ahv_mpu_diag_cleanup(&c->diagnostic);}
static int poll_report(void *context,AhvSensorDiagnosticReport *out)
{
    Integration *c=context;assert(!c->io.depth);AhvMpuDiagnostic *d=&c->diagnostic;
    memset(out,0,sizeof(*out));out->abi_version=1;out->phase=d->phase;
    out->mode=d->mode;out->flags=d->flags;out->samples=d->samples;
    out->mpu_pending=d->sensor.restore_mask;out->twi_pending=d->twi.restore_mask;
    out->stop_pending=d->twi.stop_pending;out->operation_error=d->operation_error;
    out->cleanup_error=d->cleanup_error;return 0;
}
int main(void)
{
    Integration c;init(&c.io,&c.diagnostic);AhvDiagnosticPoll poll={0};
    /* Match the observed pin/config states; the MMIO itself is synthetic. */
    c.io.regs[0][0x6c/4]=0x00010001;c.io.regs[0][0x2d8/4]=0x00010001;
    c.io.regs[1][0xfc/4]=0x77777722;c.io.mpu[0x6c]=0x3f;c.io.mpu[0x1c]=0;
    AhvDiagnosticPollOps ops={&c,poll_enter,poll_leave,poll_counter,
        poll_report,poll_open,poll_sample,poll_cleanup};
    assert(ahv_diag_poll_start(&poll,&ops,AHV_MPU_DIAG_TEMPORARY_WAKE)==0);
    assert(c.diagnostic.sensor.restore_mask==3 && c.diagnostic.twi.restore_mask==31);
    assert(c.io.mpu[0x6b]==8 && c.io.mpu[0x6c]==7 && !c.io.mpu[0x1c]);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    assert(ahv_diag_poll_tick(&poll,&out)==AHV_SENSOR_NOT_READY);
    assert(!poll.attempts && !memcmp(&out,&original,sizeof(out)));
    c.io.ticks=poll.last_attempt_ticks+AHV_DIAG_POLL_PERIOD_TICKS;
    raw_axis(&c.io,2,16384);
    assert(ahv_diag_poll_tick(&poll,&out)==0 && out.z==65536);
    original=out;c.io.mpu[0x3a]=0;
    c.io.ticks=poll.last_attempt_ticks+AHV_DIAG_POLL_PERIOD_TICKS;
    assert(ahv_diag_poll_tick(&poll,&out)==AHV_SENSOR_NOT_READY);
    assert(!memcmp(&out,&original,sizeof(out)) && poll.phase==AHV_DIAG_POLL_RUNNING);
    assert(c.diagnostic.phase==AHV_MPU_DIAG_OPEN && c.diagnostic.sensor.active);
    c.io.mpu[0x3a]=1;
    for(unsigned axis=0;axis<3;++axis) for(int sign=-1;sign<=1;sign+=2) {
        raw_axis(&c.io,axis,sign*16384);
        c.io.ticks=poll.last_attempt_ticks+AHV_DIAG_POLL_PERIOD_TICKS;
        assert(ahv_diag_poll_tick(&poll,&out)==0);
        int32_t xyz[3]={out.x,out.y,out.z};
        for(unsigned i=0;i<3;++i) assert(xyz[i]==(i==axis?sign*65536:0));
    }
    assert(poll.samples==7 && poll.not_ready==1 && poll.attempts==8);
    c.io.ticks=poll.last_attempt_ticks+AHV_DIAG_POLL_PERIOD_TICKS;
    c.io.hold_stop=1;original=out;
    assert(ahv_diag_poll_tick(&poll,&out)==AHV_TWI1_TIMEOUT);
    assert(!memcmp(&out,&original,sizeof(out)) && poll.owns);
    assert(poll.phase==AHV_DIAG_POLL_STOPPING && c.diagnostic.twi.stop_pending);
    assert(ahv_diag_poll_stop(&poll)==AHV_TWI1_TIMEOUT && poll.owns);
    assert(c.diagnostic.sensor.restore_mask && c.diagnostic.twi.restore_mask);
    c.io.hold_stop=0;c.io.persistent_write_error=-83;
    assert(ahv_diag_poll_stop(&poll)==-83 && poll.owns && c.diagnostic.sensor.restore_mask);
    assert(c.diagnostic.twi.active && c.diagnostic.twi.restore_mask);
    c.io.persistent_write_error=0;
    assert(ahv_diag_poll_stop(&poll)==0 && !poll.owns && !poll.cleanup_error);
    assert(c.diagnostic.phase==AHV_MPU_DIAG_CLOSED && !c.diagnostic.sensor.restore_mask &&
           !c.diagnostic.twi.restore_mask && !c.diagnostic.twi.stop_pending);
    assert(c.io.mpu[0x6b]==0x48 && c.io.mpu[0x6c]==0x3f && !c.io.mpu[0x1c]);
    assert(c.io.regs[0][0x6c/4]==0x00010001 && c.io.regs[0][0x2d8/4]==0x00010001 &&
           c.io.regs[1][0xfc/4]==0x77777722);
    assert(poll.operation_error==AHV_TWI1_TIMEOUT);
    unsigned stops=c.io.stops,writes=c.io.mpu_writes;
    assert(ahv_diag_poll_tick(&poll,&out)==AHV_SENSOR_NOT_READY);
    assert(ahv_diag_poll_stop(&poll)==0 && c.io.stops==stops && c.io.mpu_writes==writes);
    assert(!c.io.depth && c.io.enters==c.io.leaves);
    puts("SYNTHETIC_DIAGNOSTIC_POLL_INTEGRATION_PASS");return 0;
}
