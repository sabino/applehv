/* SPDX-License-Identifier: MIT */
/* Synthetic MMIO/I2C fixture: no phone or Apple inputs. */
#include "mpu_diagnostic.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int ahv_mpu_diag_sample_traced(AhvMpuDiagnostic *,AhvAcceleration *,uint32_t[4]);

typedef struct {
    uint32_t regs[3][1024];
    uint8_t mpu[256],pointer;
    uint64_t ticks;
    unsigned depth,enters,leaves,phase,stops,mpu_writes;
    unsigned hold_stop,nack,fail_mpu_write,apply_failed_write;
    unsigned fail_identity,foreign_control;
    int persistent_write_error;
} Model;
static int read_io(void *p,unsigned region,uint32_t off,uint32_t *out)
{
    Model *m=p;assert(m->depth==1 && region<3 && off<4096 && !(off&3));
    *out=m->regs[region][off/4];
    if(region==2 && off==8 && m->phase>=5) {
        if(m->pointer==0x75 && m->fail_identity) return -81;
        *out=m->mpu[m->pointer++];
    }
    return 0;
}
static int write_io(void *p,unsigned region,uint32_t off,uint32_t value)
{
    Model *m=p;assert(m->depth==1 && region<3 && off<4096 && !(off&3));
    if(region==2 && off==8) {
        if(m->phase==2) m->pointer=(uint8_t)value;
        else if(m->phase==3) {
            unsigned failure=++m->mpu_writes==m->fail_mpu_write;
            if(m->persistent_write_error) return m->persistent_write_error;
            if(!failure || m->apply_failed_write) m->mpu[m->pointer++]=(uint8_t)value;
            if(failure) return -82;
        }
    }
    m->regs[region][off/4]=value;
    if(region!=2 || off!=0x0c) return 0;
    if(value&16) {
        ++m->stops;
        if(!m->hold_stop) {
            m->phase=0;m->regs[2][0xc/4]=64|(value&~0xfcu);
            m->regs[2][0x10/4]=0xf8;
        }
    } else if(value&32) {
        m->regs[2][0x10/4]=m->phase?0x10:8;
        m->phase=m->phase?4:1;m->regs[2][0xc/4]=64|(value&~0xfcu)|8;
    } else if(value&8) {
        uint32_t state;
        if(m->phase==1) {state=m->nack?0x20:0x18;m->phase=2;}
        else if(m->phase==2) {state=0x28;m->phase=3;}
        else if(m->phase==4) {state=0x40;m->phase=5;}
        else if(m->phase>=5) state=(value&4)?0x50:0x58;
        else state=0x28;
        m->regs[2][0x10/4]=state;
        m->regs[2][0xc/4]=64|(value&~0xfcu)|(value&4)|8;
    }
    return 0;
}
static uint64_t counter(void *p) {Model *m=p;m->ticks+=3;return m->ticks;}
static uint32_t enter(void *p)
{Model *m=p;assert(!m->depth);m->depth=1;++m->enters;return 0x91;}
static void leave(void *p,uint32_t token)
{Model *m=p;assert(m->depth==1 && token==0x91);m->depth=0;++m->leaves;}
static AhvTwi1IO io(Model *m)
{AhvTwi1IO v={m,read_io,write_io,counter,enter,leave,120000};return v;}
static void init(Model *m,AhvMpuDiagnostic *d)
{
    memset(m,0,sizeof(*m));memset(d,0,sizeof(*d));
    m->regs[0][0x58/4]=0x01000000;
    m->regs[0][0x6c/4]=0xa5010001;m->regs[0][0x2d8/4]=0x50300001;
    m->regs[1][0xfc/4]=0x12340022;
    m->regs[2][0x10/4]=0xf8;m->regs[2][0x20/4]=0x3a;
    m->regs[2][0xc/4]=1;m->regs[2][0x14/4]=0xa5800000;
    m->mpu[0x75]=0x68;m->mpu[0x6b]=0x48;m->mpu[0x6c]=0x38;
    m->mpu[0x1c]=0x10;m->mpu[0x3a]=1;
}
static void restored(Model *m,AhvMpuDiagnostic *d)
{
    assert(d->phase==AHV_MPU_DIAG_CLOSED && !d->cleanup_error);
    assert(!d->sensor.restore_mask && !d->twi.restore_mask && !d->twi.stop_pending);
    assert(m->regs[0][0x6c/4]==0xa5010001 && m->regs[0][0x2d8/4]==0x50300001);
    assert(m->regs[1][0xfc/4]==0x12340022 && m->regs[2][0x14/4]==0xa5800000);
    assert((m->regs[2][0xc/4]&0xc4)==0 && (m->regs[2][0xc/4]&~0xfcu)==1);
    assert(m->enters==m->leaves && !m->depth);
}
static void raw_axis(Model *m,unsigned axis,int value)
{
    memset(m->mpu+0x3b,0,6);
    m->mpu[0x3b+axis*2]=(uint8_t)((uint16_t)value>>8);
    m->mpu[0x3c+axis*2]=(uint8_t)value;
}
static void readonly_and_gravity(void)
{
    Model m;AhvMpuDiagnostic d;init(&m,&d);AhvTwi1IO v=io(&m);
    assert(ahv_mpu_diag_open(&d,&v,AHV_MPU_DIAG_READ_ONLY)==0);
    assert(d.flags&AHV_MPU_DIAG_SLEEPING);
    assert(!m.mpu_writes && !d.sensor.restore_mask);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    assert(ahv_mpu_diag_sample(&d,&out)==AHV_SENSOR_NOT_READY); /* sleeping +/-8g */
    assert(!memcmp(&out,&original,sizeof(out)) && !m.mpu_writes);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);

    init(&m,&d);v=io(&m);m.mpu[0x6b]=8;m.mpu[0x6c]=0;
    assert(ahv_mpu_diag_open(&d,&v,0)==0);
    assert(ahv_mpu_diag_sample(&d,&out)==AHV_SENSOR_CONFLICT); /* awake +/-8g */
    assert(!memcmp(&out,&original,sizeof(out)) && !m.mpu_writes);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    assert(ahv_mpu_diag_open(&d,&v,0)==AHV_TWI1_BUSY);

    init(&m,&d);v=io(&m);m.mpu[0x1c]=0;
    assert(ahv_mpu_diag_open(&d,&v,0)==0);
    assert(ahv_mpu_diag_sample(&d,&out)==AHV_SENSOR_NOT_READY && !m.mpu_writes);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);

    init(&m,&d);v=io(&m);m.mpu[0x6b]=8;m.mpu[0x6c]=0;m.mpu[0x1c]=0;
    assert(ahv_mpu_diag_open(&d,&v,0)==0);
    assert(ahv_mpu_diag_sample(&d,&out)==AHV_SENSOR_NOT_READY);
    m.ticks+=480000;
    for(unsigned axis=0;axis<3;++axis) for(int sign=-1;sign<=1;sign+=2) {
        raw_axis(&m,axis,sign*16384);
        assert(ahv_mpu_diag_sample(&d,&out)==0);
        int32_t xyz[3]={out.x,out.y,out.z};
        for(unsigned i=0;i<3;++i) assert(xyz[i]==(i==axis?sign*65536:0));
    }
    assert(d.samples==6 && !m.mpu_writes);
    AhvMpu6050Snapshot s;
    m.mpu[0x6b]|=0x40;
    assert(ahv_mpu_diag_probe(&d,&s)==0 && (d.flags&AHV_MPU_DIAG_SLEEPING));
    original=out;assert(ahv_mpu_diag_sample(&d,&out)==AHV_SENSOR_NOT_READY);
    assert(!memcmp(&out,&original,sizeof(out)));
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
}
static void wake_and_failure_ownership(void)
{
    Model m;AhvMpuDiagnostic d;init(&m,&d);AhvTwi1IO v=io(&m);
    assert(ahv_mpu_diag_open(&d,&v,1)==0 && m.mpu_writes==3);
    assert(d.sensor.restore_mask==7 && m.mpu[0x6b]==8 && !m.mpu[0x6c] && !m.mpu[0x1c]);
    AhvMpu6050Snapshot s;assert(ahv_mpu_diag_probe(&d,&s)==0 && s.power1==8);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    m.ticks+=480000;raw_axis(&m,2,16384);m.hold_stop=1;
    assert(ahv_mpu_diag_sample(&d,&out)==AHV_TWI1_TIMEOUT);
    assert(!memcmp(&out,&original,sizeof(out)) && d.phase==AHV_MPU_DIAG_CLOSING);
    assert(d.twi.faulted && d.twi.stop_pending && d.sensor.restore_mask==7);
    uint32_t lease=d.twi.restore_mask;
    assert(ahv_mpu_diag_cleanup(&d)==AHV_TWI1_TIMEOUT);
    assert(d.sensor.restore_mask==7 && d.twi.restore_mask==lease);
    assert(ahv_mpu_diag_probe(&d,&s)==AHV_SENSOR_NOT_READY);
    m.hold_stop=0;m.persistent_write_error=-83;
    assert(ahv_mpu_diag_cleanup(&d)==-83 && d.sensor.restore_mask==7);
    assert(!d.twi.stop_pending && !d.twi.faulted && d.twi.active);
    assert(d.twi.restore_mask==lease && d.operation_error==AHV_TWI1_TIMEOUT);
    m.persistent_write_error=0;
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    assert(m.mpu[0x6b]==0x48 && m.mpu[0x6c]==0x38 && m.mpu[0x1c]==0x10);
    unsigned writes=m.mpu_writes;
    assert(ahv_mpu_diag_cleanup(&d)==0 && m.mpu_writes==writes);

    init(&m,&d);v=io(&m);assert(ahv_mpu_diag_open(&d,&v,1)==0);
    m.mpu[0x1c]=8;
    assert(ahv_mpu_diag_cleanup(&d)==AHV_SENSOR_CONFLICT);
    assert(d.sensor.restore_mask==4 && d.twi.restore_mask);
    m.mpu[0x1c]=0;assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
}
static void failed_start_and_quiesce(void)
{
    Model m;AhvMpuDiagnostic d;AhvTwi1IO v;
    for(unsigned applied=0;applied<2;++applied) for(unsigned n=1;n<=3;++n) {
        init(&m,&d);v=io(&m);m.fail_mpu_write=n;m.apply_failed_write=applied;
        assert(ahv_mpu_diag_open(&d,&v,1)==-82 && d.operation_error==-82);
        assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
        assert(m.mpu[0x6b]==0x48 && m.mpu[0x6c]==0x38 && m.mpu[0x1c]==0x10);
    }
    init(&m,&d);v=io(&m);m.nack=1;
    assert(ahv_mpu_diag_open(&d,&v,0)==AHV_TWI1_STATUS && !d.flags);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    init(&m,&d);v=io(&m);m.fail_identity=1;
    assert(ahv_mpu_diag_open(&d,&v,0)==-81 && !d.flags);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    init(&m,&d);v=io(&m);m.mpu[0x75]=0x70;
    assert(ahv_mpu_diag_open(&d,&v,1)==AHV_SENSOR_ID && !m.mpu_writes && !d.flags);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);

    init(&m,&d);v=io(&m);assert(ahv_mpu_diag_open(&d,&v,1)==0);
    uint32_t lease=d.twi.restore_mask;unsigned stops=m.stops;
    m.regs[2][0xc/4]|=32;m.regs[2][0x10/4]=8;
    assert(ahv_twi1_quiesce(&d.twi)==AHV_TWI1_BUSY && m.stops==stops);
    assert(d.twi.restore_mask==lease && d.twi.active);
    m.regs[2][0xc/4]=64|128|1;
    assert(ahv_twi1_quiesce(&d.twi)==AHV_SENSOR_CONFLICT && m.stops==stops);
    m.regs[2][0xc/4]=64|1;m.regs[2][0x10/4]=0xf8;
    assert(ahv_twi1_quiesce(&d.twi)==0 && d.twi.restore_mask==lease);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    memset(&d,0,sizeof(d));assert(ahv_mpu_diag_cleanup(&d)==0);
}
static void probe_failure_and_unrelated_fields(void)
{
    Model m;AhvMpuDiagnostic d;init(&m,&d);AhvTwi1IO v=io(&m);
    assert(ahv_mpu_diag_open(&d,&v,1)==0);
    AhvMpu6050Snapshot out;memset(&out,0xa5,sizeof(out));AhvMpu6050Snapshot original=out;
    m.fail_identity=1;
    assert(ahv_mpu_diag_probe(&d,&out)==-81 && d.operation_error==-81);
    assert(!memcmp(&out,&original,sizeof(out)) && d.phase==AHV_MPU_DIAG_CLOSING);
    AhvAcceleration a;
    assert(ahv_mpu_diag_sample(&d,&a)==AHV_SENSOR_NOT_READY && d.operation_error==-81);
    m.fail_identity=0;
    /* Preserve later unrelated fields while restoring every owned field. */
    m.mpu[0x6b]|=1;m.mpu[0x6c]|=1;m.mpu[0x1c]|=1;
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    assert(m.mpu[0x6b]==0x49 && m.mpu[0x6c]==0x39 && m.mpu[0x1c]==0x11);
    assert(d.operation_error==-81);
}
static void retryable_not_ready_trace(void)
{
    Model m;AhvMpuDiagnostic d;init(&m,&d);AhvTwi1IO v=io(&m);
    assert(ahv_mpu_diag_open(&d,&v,1)==0);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration original=out;
    uint32_t trace[4],leases=d.twi.restore_mask,writes=m.mpu_writes;
    unsigned stops=m.stops;
    assert(ahv_mpu_diag_sample_traced(&d,&out,trace)==AHV_SENSOR_NOT_READY);
    assert(trace[0]==UINT32_MAX && !trace[1] && trace[2]==UINT32_MAX && !trace[3]);
    assert(m.stops==stops && !memcmp(&out,&original,sizeof(out)));
    m.ticks+=480000;raw_axis(&m,2,16384);
    Model plain=m;AhvMpuDiagnostic plain_d=d;plain_d.twi.io.context=&plain;
    AhvAcceleration plain_out;
    assert(ahv_mpu_diag_sample(&plain_d,&plain_out)==0);
    assert(ahv_mpu_diag_sample_traced(&d,&out,trace)==0 && out.z==65536);
    assert(out.x==plain_out.x && out.y==plain_out.y && out.z==plain_out.z &&
           out.timestamp_ticks==plain_out.timestamp_ticks);
    assert(m.ticks==plain.ticks && m.stops==plain.stops && m.mpu_writes==plain.mpu_writes);
    assert(d.samples==1 && trace[0]==0x1c && trace[1]==1 && !trace[2] && !trace[3]);
    /* The next existing status read says no new sample; this is retryable. */
    original=out;m.mpu[0x3a]=0;
    plain=m;plain_d=d;plain_d.twi.io.context=&plain;
    assert(ahv_mpu_diag_sample(&plain_d,&plain_out)==AHV_SENSOR_NOT_READY);
    assert(ahv_mpu_diag_sample_traced(&d,&out,trace)==AHV_SENSOR_NOT_READY);
    assert(m.ticks==plain.ticks && m.stops==plain.stops && m.mpu_writes==plain.mpu_writes);
    assert(trace[0]==0x3a && trace[1]==1 && !trace[2] && !trace[3]);
    assert(!memcmp(&out,&original,sizeof(out)) && d.samples==1);
    assert(d.phase==AHV_MPU_DIAG_OPEN && d.sensor.active && d.operation_error==-3);
    assert(d.twi.stage==6 && d.twi.status==0x58 && !d.twi.last_error &&
           !d.twi.cleanup_error && !d.twi.stop_pending && d.twi.restore_mask==leases);
    assert(!d.cleanup_error && m.mpu_writes==writes);
    m.mpu[0x3a]=1;raw_axis(&m,2,-16384);
    assert(ahv_mpu_diag_sample_traced(&d,&out,trace)==0 && out.z==-65536);
    assert(d.samples==2 && !d.operation_error && d.phase==AHV_MPU_DIAG_OPEN);
    assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
    /* A failed existing read has no valid byte and keeps its true error. */
    init(&m,&d);v=io(&m);assert(ahv_mpu_diag_open(&d,&v,1)==0);
    m.ticks+=480000;m.nack=1;memset(&out,0xa5,sizeof(out));original=out;
    assert(ahv_mpu_diag_sample_traced(&d,&out,trace)==AHV_TWI1_STATUS);
    assert(trace[0]==0x6b && trace[1]==1 && trace[2]==UINT32_MAX &&
           (int32_t)trace[3]==AHV_TWI1_STATUS);
    assert(!memcmp(&out,&original,sizeof(out)) && d.phase==AHV_MPU_DIAG_CLOSING);
    m.nack=0;assert(ahv_mpu_diag_cleanup(&d)==0);restored(&m,&d);
}
int main(void)
{
    readonly_and_gravity();wake_and_failure_ownership();failed_start_and_quiesce();
    probe_failure_and_unrelated_fields();retryable_not_ready_trace();
    puts("SYNTHETIC_MPU_DIAGNOSTIC_PASS");return 0;
}
