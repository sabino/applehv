/* SPDX-License-Identifier: MIT */
#include "accel_lifecycle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t regs[256];
    uint64_t time;
    unsigned writes,arms,cancels,emits;
    uint32_t interval;
    int arm_error,cancel_error,emit_error,write_error;
    AhvAcceleration last;
} Model;
static int rd(void *p,uint8_t addr,uint8_t reg,uint8_t *out,uint32_t n)
{
    Model *m=p;assert(addr==0x68 && n<=6 && (unsigned)reg+n<=256);
    memcpy(out,m->regs+reg,n);return 0;
}
static int wr(void *p,uint8_t addr,uint8_t reg,const uint8_t *in,uint32_t n)
{
    Model *m=p;assert(addr==0x68 && n==1);
    ++m->writes;if(m->write_error)return m->write_error;
    memcpy(m->regs+reg,in,n);return 0;
}
static uint64_t counter(void *p) {return ((Model *)p)->time;}
static int arm(void *p,uint32_t us)
{Model *m=p;++m->arms;m->interval=us;return m->arm_error;}
static int cancel(void *p)
{Model *m=p;++m->cancels;return m->cancel_error;}
static int emit(void *p,const AhvAcceleration *s)
{Model *m=p;++m->emits;m->last=*s;return m->emit_error;}
static void init(Model *m,AhvAccelLifecycle *s)
{
    memset(m,0,sizeof(*m));memset(s,0,sizeof(*s));
    m->regs[0x75]=0x68;m->regs[0x6b]=0x48;
    m->regs[0x6c]=0x38;m->regs[0x1c]=0x10;
    m->regs[0x3a]=1;m->regs[0x3b]=0x40;m->regs[0x3e]=0x01;
    AhvSensorBus bus={m,rd,wr,counter};
    AhvAccelCallbacks callbacks={m,arm,cancel,emit};
    int8_t axes[9]={0,-1,0,1,0,0,0,0,1};
    assert(ahv_accel_init(s,&bus,&callbacks,axes,24000)==0);
    assert(!m->writes && !m->arms && !s->enabled);
}
static void client_lifecycle(void)
{
    Model m;AhvAccelLifecycle s;init(&m,&s);
    assert(ahv_accel_set_interval(&s,1)==0 && m.interval==10000);
    assert(s.enabled && s.timer_pending && m.regs[0x6b]==8);
    assert(ahv_accel_poll(&s)==AHV_SENSOR_NOT_READY && !m.emits);
    assert(s.timer_pending);m.time=480000;
    assert(ahv_accel_poll(&s)==0 && m.emits==1 && s.samples==1);
    assert(m.last.x==-4 && m.last.y==65536 && m.last.z==0);
    assert(ahv_accel_set_interval(&s,100000)==0 && m.interval==100000);
    assert(ahv_accel_set_interval(&s,0)==0 && !s.enabled && !s.timer_pending);
    assert(m.regs[0x6b]==0x48 && m.regs[0x6c]==0x38 && m.regs[0x1c]==0x10);
    assert(ahv_accel_poll(&s)==AHV_SENSOR_NOT_READY && m.emits==1);
    assert(ahv_accel_set_interval(&s,UINT32_MAX)==AHV_SENSOR_INVALID);
    assert(ahv_accel_set_interval(&s,100000)==0);
    assert(ahv_accel_shutdown(&s)==0 && s.shutting_down);
    assert(ahv_accel_set_interval(&s,100000)==AHV_SENSOR_NOT_READY);
    assert(ahv_accel_enable(&s,1)==AHV_SENSOR_NOT_READY);
    assert(ahv_accel_poll(&s)==AHV_SENSOR_NOT_READY && m.emits==1);
    unsigned writes=m.writes;
    assert(ahv_accel_shutdown(&s)==0 && m.writes==writes);
}
static void fault_ownership(void)
{
    Model m;AhvAccelLifecycle s;init(&m,&s);m.arm_error=-70;m.cancel_error=-71;
    assert(ahv_accel_set_interval(&s,100000)==-70);
    assert(!s.enabled && s.timer_pending && s.cleanup_error==-71);
    assert(!s.sensor.restore_mask);
    assert(ahv_accel_shutdown(&s)==-71 && s.timer_pending);
    m.cancel_error=0;
    assert(ahv_accel_shutdown(&s)==0 && !s.timer_pending);
    init(&m,&s);assert(ahv_accel_set_interval(&s,100000)==0);
    m.write_error=-72;
    assert(ahv_accel_shutdown(&s)==-72 && s.sensor.restore_mask);
    assert(!s.enabled && !s.timer_pending && s.shutting_down);
    assert(ahv_accel_poll(&s)==AHV_SENSOR_NOT_READY && !m.emits);
    m.write_error=0;assert(ahv_accel_shutdown(&s)==0 && !s.sensor.restore_mask);
    init(&m,&s);assert(ahv_accel_set_interval(&s,100000)==0);
    m.time=480000;m.emit_error=-73;
    assert(ahv_accel_poll(&s)==-73 && !s.enabled && !s.timer_pending);
    assert(!s.sensor.restore_mask && !s.samples);
    init(&m,&s);assert(ahv_accel_set_interval(&s,100000)==0);
    m.regs[0x1c]=8;m.time=480000;
    assert(ahv_accel_poll(&s)==AHV_SENSOR_CONFLICT && !m.emits);
    assert(s.sensor.restore_mask && s.cleanup_error==AHV_SENSOR_CONFLICT);
    m.regs[0x1c]=0;assert(ahv_accel_shutdown(&s)==0);
}
int main(void)
{
    client_lifecycle();fault_ownership();
    puts("SYNTHETIC_ACCEL_LIFECYCLE_PASS");return 0;
}
