/* SPDX-License-Identifier: MIT */
/* Synthetic CSI with an independently latched DMA address. */
#include "camera_session.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

_Alignas(4096) static uint8_t memory[4][0xa0000];
static const AhvSensorSetting settings[]={
    {0x3008,0x42,0,0},{0x3503,0,3,1},{0x3820,6,6,0},{0x3821,0,6,0}};
typedef struct {
    AhvCameraSession session;
    AhvCameraSessionPlan plan;
    AhvCaptureIO io;
    uint32_t ccu[1024],csi[64],saved_ccu[1024],saved_csi[64];
    uint8_t sensor[65536];
    uint64_t ticks;
    int hardware_current,fail_device,fail_cpu,sensor_fail,read_mismatch,idle_stuck;
    unsigned writes,frame_number,device_sync[4],cpu_sync[4];
} Fake;
static uint32_t cr(void *p,uint32_t off) { return ((Fake *)p)->ccu[off/4]; }
static void cw(void *p,uint32_t off,uint32_t v)
{
    Fake *f=p;++f->writes;f->ccu[off/4]=v;
}
static uint32_t sr(void *p,uint32_t off)
{
    Fake *f=p;
    if (off==0x6c) return f->idle_stuck?2:0;
    return f->csi[off/4];
}
static void sw(void *p,uint32_t off,uint32_t v)
{
    Fake *f=p;++f->writes;
    if (off==0x74) f->csi[off/4]&=~v;
    else f->csi[off/4]=v;
}
static int rr(void *p,uint16_t reg,uint8_t *v)
{
    Fake *f=p;*v=f->sensor[reg];
    if (reg==0x3820 && f->read_mismatch) *v^=4;
    return 0;
}
static int rw(void *p,uint16_t reg,uint8_t v)
{
    Fake *f=p;
    if (f->sensor_fail && reg==0x3503) return -1;
    f->sensor[reg]=v;
    if (reg==0x3008 && v==2) {
        assert(f->csi[0]==1 && f->csi[2]==2);
        assert(f->csi[0x50/4]==0x06400400 && f->device_sync[0]==1);
    }
    return 0;
}
static uint64_t counter(void *p) { Fake *f=p;return f->ticks+=2400; }
static int delay(void *p,uint32_t ticks) { ((Fake *)p)->ticks+=ticks;return 1; }
static int sync_buffer(void *p,uint32_t index,int cpu)
{
    Fake *f=p;assert(index<4);
    if (cpu) {
        /* This assertion uses actual simulated DMA, not the driver's state. */
        assert(!(f->csi[2]&2) || (int)index!=f->hardware_current);
        ++f->cpu_sync[index];return f->fail_cpu?-1:0;
    }
    assert(f->session.owner[index]==AHV_CAMERA_BUFFER_FREE);
    ++f->device_sync[index];return f->fail_device?-1:0;
}
static void init(Fake *f)
{
    memset(f,0,sizeof(*f));memset(memory,0xa5,sizeof(memory));
    f->hardware_current=-1;f->ccu[0x28/4]=0x90041811;
    f->ccu[0x64/4]=0x201018;f->ccu[0x134/4]=0x8000;
    f->ccu[0x890/4]=0xabcdef20;f->ccu[0x894/4]=0x98760000;
    f->csi[0x44/4]=0x400;f->csi[0x80/4]=0x1234;
    f->sensor[0x3808]=1;f->sensor[0x3809]=64;f->sensor[0x380a]=0;f->sensor[0x380b]=240;
    f->sensor[0x4300]=0x3f;f->sensor[0x3820]=0x41;f->sensor[0x3821]=7;
    f->sensor[0x3501]=6;f->sensor[0x3502]=0x40;f->sensor[0x350b]=32;
    f->io=(AhvCaptureIO){f,cr,cw,sr,sw,rr,rw,counter,delay,0};
    f->plan.sensor=(AhvCapturePlan){320,240,AHV_UYVY,0x59001000,320*240*2,
                                    memory[0]+4096,settings,4};
    f->plan.buffer_sync=sync_buffer;
    for (unsigned i=0;i<4;++i)
        f->plan.buffers[i]=(AhvCameraBuffer){memory[i]+4096,0x59001000+i*0xa0000};
    memcpy(f->saved_ccu,f->ccu,sizeof(f->ccu));memcpy(f->saved_csi,f->csi,sizeof(f->csi));
}
static void event(Fake *f,unsigned status)
{
    f->ticks+=800000;
    if ((status&2) && f->hardware_current>=0) {
        unsigned n=(unsigned)f->hardware_current;
        assert(f->session.owner[n]!=AHV_CAMERA_BUFFER_CPU);
        ++f->frame_number;
        for (unsigned j=0;j<320*240*2;++j)
            memory[n][4096+j]=(j&1)?(uint8_t)(j/2+f->frame_number):128;
    }
    if (status&0x80) {
        uint32_t physical=(f->csi[0x50/4]<<2)+0x40000000;
        f->hardware_current=-1;
        for (unsigned n=0;n<4;++n)
            if (f->plan.buffers[n].dma_physical==physical) f->hardware_current=(int)n;
        assert(f->hardware_current>=0);
        assert(f->session.owner[f->hardware_current]!=AHV_CAMERA_BUFFER_CPU);
    }
    f->csi[0x74/4]|=status;
}
static void poll(Fake *f,unsigned status)
{
    event(f,status);assert(!ahv_camera_session_poll(&f->session));
}
static void restored(Fake *f)
{
    assert(!f->session.active && f->session.result.restored);
    assert(!memcmp(f->ccu,f->saved_ccu,sizeof(f->ccu)));
    assert(!memcmp(f->csi,f->saved_csi,sizeof(f->csi)));
}
static void flow(Fake *f)
{
    init(f);assert(!ahv_camera_session_begin(&f->session,&f->io,&f->plan));
    assert(f->sensor[0x3820]==0x47 && f->sensor[0x3821]==1);
    unsigned writes=f->writes;
    assert(ahv_camera_session_begin(&f->session,&f->io,&f->plan)==AHV_CAPTURE_ARGUMENT);
    assert(f->writes==writes && f->session.active);
    AhvCapturedFrame frame={0};
    poll(f,2); /* Startup FD before first VS must not yield an image. */
    assert(ahv_camera_session_acquire(&f->session,&frame)==AHV_CAMERA_FRAME_NONE);
    poll(f,0x80);assert(f->session.current==0 && f->session.pending==1);
    poll(f,2);assert(ahv_camera_session_acquire(&f->session,&frame)==AHV_CAMERA_FRAME_NONE);
    poll(f,0x80);assert(!ahv_camera_session_acquire(&f->session,&frame));
    assert(frame.index==0 && frame.sequence==1 && frame.pixels[1]==1);
    AhvStreamSample sample;
    assert(!ahv_camera_session_sample(&f->session,&frame,&sample));
    assert(sample.diagnostics_valid && sample.exposure_lines==100 && sample.gain16==32);
    uint8_t before[320*240*2];memcpy(before,(const void *)frame.pixels,sizeof(before));
    /* Hold a CPU frame while all other slots fill, then repeatedly reuse
     * the current hardware address. The held image must remain untouched. */
    for (unsigned i=0;i<90;++i) poll(f,0x82);
    assert(!memcmp(before,(const void *)frame.pixels,sizeof(before)));
    assert(f->session.pending==-1 && f->session.owner[0]==AHV_CAMERA_BUFFER_CPU);
    assert(!ahv_camera_session_release(&f->session,0));
    assert(ahv_camera_session_release(&f->session,0)==AHV_CAPTURE_ARGUMENT);
    poll(f,0x82); /* Programs the freed slot, without promoting it yet. */
    assert(f->session.pending==0 && f->session.current!=0);
    poll(f,0x82);
    assert(f->session.current==0);
    assert(!ahv_camera_session_acquire(&f->session,&frame));
    assert(frame.sequence==f->session.next_sequence && frame.index!=0);
    assert(f->session.dropped>=1);
    assert(!ahv_camera_session_release(&f->session,frame.index));
    /* Coalesced/delayed interrupts: several sensor frames may elapse while
     * pending becomes hardware-current. CPU handoff must still be disjoint. */
    for (unsigned i=0;i<50;++i) {
        event(f,0x82);event(f,0x82);event(f,0x82);
        assert(!ahv_camera_session_poll(&f->session));
        int rc=ahv_camera_session_acquire(&f->session,&frame);
        assert(rc==0 || rc==AHV_CAMERA_FRAME_NONE);
        if (!rc) {
            assert((int)frame.index!=f->hardware_current);
            assert(!ahv_camera_session_release(&f->session,frame.index));
        }
    }
    assert(!ahv_camera_session_end(&f->session));restored(f);
    assert(f->session.result.guard_ok && f->session.result.sensor_standby);
    writes=f->writes;assert(!ahv_camera_session_end(&f->session));assert(f->writes==writes);
}
static void failures(Fake *f)
{
    for (unsigned mode=0;mode<8;++mode) {
        init(f);
        if (mode==0) f->plan.buffers[1]=f->plan.buffers[0];
        if (mode==1) f->plan.buffers[3].dma_physical=0x59300000;
        if (mode==2) f->plan.buffers[1].frame=memory[0]+8192;
        if (mode==3) f->sensor_fail=1;
        if (mode==4) f->read_mismatch=1;
        if (mode==5) f->fail_device=1;
        if (mode==6) memory[0][0]=0;
        if (mode==7) f->ccu[0x28/4]=0;
        assert(ahv_camera_session_begin(&f->session,&f->io,&f->plan)<0);
        assert(!f->session.active && f->sensor[0x3008]!=2);
        if (mode<3 || mode>=6) assert(!f->writes);
        else restored(f);
    }
    for (unsigned mode=0;mode<6;++mode) {
        init(f);assert(!ahv_camera_session_begin(&f->session,&f->io,&f->plan));
        poll(f,0x82);poll(f,0x82);
        if (mode==0) f->csi[0x74/4]=4;
        if (mode==1) f->ticks+=48000000;
        if (mode==2) f->fail_cpu=1;
        if (mode==3) memory[0][4096+320*240*2]=0;
        if (mode==4) memset(memory[0]+4096+320*2,0xa5,320*2);
        if (mode==5) f->idle_stuck=1;
        AhvCapturedFrame frame={0};
        int rc=mode<2?ahv_camera_session_poll(&f->session):
               mode==5?ahv_camera_session_end(&f->session):
                       ahv_camera_session_acquire(&f->session,&frame);
        assert(rc<0 && !f->session.active && f->sensor[0x3008]==0x42);
        if (mode!=2 && mode!=5) restored(f);
        else assert(f->session.result.restore_error);
    }
}
int main(void)
{
    static Fake f;flow(&f);failures(&f);
    puts("CAMERA_CONTINUOUS_DMA_OWNERSHIP_PASS");return 0;
}
