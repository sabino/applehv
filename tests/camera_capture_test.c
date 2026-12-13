/* SPDX-License-Identifier: MIT */
/* Synthetic receiver, never evidence of a physical camera frame. */
#include "camera_capture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t scratch[0x100000];
typedef struct {
    uint32_t ccu[1024], csi[64], original_ccu[1024], original_csi[64];
    uint8_t sensor[65536];
    uint64_t time;
    unsigned writes, polls, fail_write, never_done, overflow, flat, corrupt_guard;
    unsigned idle_stuck, time_stopped, restore_fail, read_mismatch, delay_fail;
    unsigned never_sync, filled, split_startup;
    unsigned dma_to_device, dma_to_cpu, fail_sync_device, fail_sync_cpu;
    unsigned streaming, samples, abort_sample, sensor_starts, diagnostics, poison_after;
    unsigned orientation_mismatch;
    uint32_t width, height, format;
} Fake;
static uint32_t cr(void *p,uint32_t off) { return ((Fake *)p)->ccu[off/4]; }
static void fill_frame(Fake *f)
{
    uint8_t *frame=scratch+4096;
    for (unsigned n=0;n<f->width*f->height*2;++n)
        frame[n]=(n&1)==f->format ? (f->flat ? 0 : (n/2)&255) : 128;
    if (f->corrupt_guard) frame[f->width*f->height*2]=0;
    if (f->poison_after && f->samples>=f->poison_after)
        memset(frame+f->width*2,0xa5,f->width*2);
    f->filled=1;
}
static void cw(void *p,uint32_t off,uint32_t value)
{
    Fake *f=p;++f->writes;
    assert(off==0x64 || off==0x100 || off==0x134 || off==0x2c4 || off==0x890 || off==0x894);
    if (f->restore_fail && off==0x100 && !(value&2)) return;
    f->ccu[off/4]=value;
}
static uint32_t sr(void *p,uint32_t off)
{
    Fake *f=p;
    if (off==0x74 && f->sensor[0x3008]==2) {
        ++f->polls;
        if (f->polls==3) return f->never_sync ? 2 : (f->split_startup ? 0x80 : 0x82);
        if (f->polls==4 && f->split_startup) return 2;
        if (f->polls>=6 && !f->never_done) {
            if (!f->filled) fill_frame(f);
            return f->overflow ? 6 : 2;
        }
    }
    if (off==0x6c) return f->idle_stuck ? 2 : 0;
    return f->csi[off/4];
}
static void sw(void *p,uint32_t off,uint32_t value)
{
    Fake *f=p;
    assert(off==0 || off==4 || off==8 || off==0x44 || off==0x4c || off==0x50 ||
           off==0x58 || off==0x60 || off==0x70 || off==0x74 || off==0x80 || off==0x84 || off==0x88);
    assert(off!=0x70 || value==0); /* polling never enables an IRQ */
    if (off==0x74) f->csi[off/4]&=~value;
    else {
        if (off==8 && value==2 && f->streaming) { f->polls=0; f->filled=0; }
        f->csi[off/4]=value;
    }
}
static int rr(void *p,uint16_t reg,uint8_t *value)
{
    Fake *f=p;*value=f->sensor[reg];
    if (f->read_mismatch && reg==0x3808) *value^=1;
    if (f->orientation_mismatch && reg==0x3820 && (*value&6)==6) *value^=4;
    return 0;
}
static int rw(void *p,uint16_t reg,uint8_t value)
{
    Fake *f=p;
    assert(reg!=0x3100);
    if (f->fail_write && reg==0x3503) return -1;
    f->sensor[reg]=value;
    if (reg==0x3008 && value==2) {
        ++f->sensor_starts;
        assert(f->dma_to_device==1 && !f->dma_to_cpu);
        assert(f->csi[0]==1 && f->csi[2]==2);
        assert(f->csi[0x44/4]==(0x800u|(f->format ? 0x200u : 0)));
        assert(f->csi[1]==0x50000);
        assert(f->csi[0x50/4]==0x06400400 && f->csi[0x58/4]==0x06400400 && f->csi[0x60/4]==0x06400400);
        assert(f->csi[0x80/4]==((f->width*2)<<16));
        assert(f->csi[0x84/4]==(f->height<<16) && f->csi[0x88/4]==f->width*2);
        assert((f->ccu[0x890/4]&0x77777707)==0x22222202);
        assert((f->ccu[0x894/4]&0x7777)==0x2222);
    }
    return 0;
}
static uint64_t counter(void *p)
{
    Fake *f=p;if (!f->time_stopped) f->time+=240000;return f->time;
}
static int delay(void *p,uint32_t ticks)
{
    Fake *f=p;assert(ticks==24000);f->time+=ticks;return !f->delay_fail;
}
static int dma_sync(void *p,int cpu)
{
    Fake *f=p;
    if (!cpu) { ++f->dma_to_device; return f->fail_sync_device ? -1 : 0; }
    ++f->dma_to_cpu;
    if (f->streaming && f->sensor[0x3008]==2) {
        assert(!(f->csi[0]&1) && !(f->csi[2]&3));
    } else {
        assert(!memcmp(f->ccu,f->original_ccu,sizeof(f->ccu)) || f->restore_fail);
        assert(f->sensor[0x3008]!=2);
    }
    return f->fail_sync_cpu ? -1 : 0;
}
static const AhvSensorSetting settings[]={{0x3008,0x42,0,0},{0x3503,0x03,0x03,1}};
static AhvCapturePlan plan(Fake *f)
{
    return (AhvCapturePlan){f->width,f->height,f->format,0x59001000,
        f->width*f->height*2,scratch+4096,settings,2};
}
static void init(Fake *f,uint32_t width,uint32_t height,uint32_t format)
{
    memset(f,0,sizeof(*f));memset(scratch,0xa5,sizeof(scratch));
    f->width=width;f->height=height;f->format=format;
    f->ccu[0x28/4]=0x90041811;f->ccu[0x64/4]=0x00201018;
    f->ccu[0x134/4]=0x8000;f->ccu[0x2c4/4]=0x00201019;
    f->ccu[0x890/4]=0xabcdef20;f->ccu[0x894/4]=0x98760000;
    f->csi[0x44/4]=0x400;f->csi[0x80/4]=0x1234;
    f->sensor[0x3808]=width>>8;f->sensor[0x3809]=width;
    f->sensor[0x380a]=height>>8;f->sensor[0x380b]=height;
    f->sensor[0x4300]=format ? 0x3f : 0x30;f->sensor[0x3503]=0xa0;
    memcpy(f->original_ccu,f->ccu,sizeof(f->ccu));
    memcpy(f->original_csi,f->csi,sizeof(f->csi));
}
static int run(Fake *f,AhvCapturePlan *p,AhvCaptureResult *r)
{
    AhvCaptureIO io={f,cr,cw,sr,sw,rr,rw,counter,delay,dma_sync};
    return ahv_camera_capture(&io,p,r);
}
static void restored(Fake *f,AhvCaptureResult *r)
{
    assert(r->restored && !r->restore_error);
    assert(!memcmp(f->ccu,f->original_ccu,sizeof(f->ccu)));
    assert(!memcmp(f->csi,f->original_csi,sizeof(f->csi)));
}
static void orientation_tests(void)
{
    static Fake f;AhvCaptureResult r;
    const uint8_t original[]={0,1,0x41,0xff};
    for(unsigned n=0;n<4;++n)for(unsigned controls=0;controls<4;++controls){
        init(&f,320,240,AHV_UYVY);
        AhvSensorSetting scan[]={
            {0x3820,original[n],0,0},{0x3821,original[3-n],0,0},
            {0x3820,(controls&1)?6:0,6,0},{0x3821,(controls&2)?6:0,6,0}};
        AhvCapturePlan p=plan(&f);p.settings=scan;p.setting_count=4;
        assert(!run(&f,&p,&r));restored(&f,&r);
        assert(r.orientation_verified && r.sensor_flip_register==f.sensor[0x3820]);
        assert(r.sensor_mirror_register==f.sensor[0x3821]);
        assert((f.sensor[0x3820]&~6)==(original[n]&~6));
        assert((f.sensor[0x3821]&~6)==(original[3-n]&~6));
        assert((f.sensor[0x3820]&6)==((controls&1)?6:0));
        assert((f.sensor[0x3821]&6)==((controls&2)?6:0));
    }
    init(&f,320,240,AHV_UYVY);f.orientation_mismatch=1;
    AhvSensorSetting scan[]={{0x3820,0x41,0,0},{0x3820,6,6,0}};
    AhvCapturePlan p=plan(&f);p.settings=scan;p.setting_count=2;
    assert(run(&f,&p,&r)==AHV_CAPTURE_SENSOR);restored(&f,&r);
    assert(!r.orientation_verified && !f.sensor_starts && r.failed_sensor_register==0x3820);
}
static void stats_tests(void)
{
    uint8_t bytes[]={17,0,34,31,51,32,68,63,255,255,255,255,
                     17,64,34,127,51,128,68,255,255,255,255,255};
    AhvFrameStats s;
    assert(!ahv_frame_stats(bytes,sizeof(bytes),4,2,12,AHV_UYVY,&s));
    assert(s.crc32==0xe73b5696u && s.samples==8 && s.luma_sum==700);
    assert(s.luma_min==0 && s.luma_max==255 && s.mean_milli==87500);
    const uint32_t histogram[]={2,2,1,1,1,0,0,1};
    assert(!memcmp(s.histogram,histogram,sizeof(histogram)));
    for (unsigned row=0;row<2;++row) for (unsigned n=0;n<8;n+=2) {
        uint8_t tmp=bytes[row*12+n];bytes[row*12+n]=bytes[row*12+n+1];bytes[row*12+n+1]=tmp;
    }
    assert(!ahv_frame_stats(bytes,sizeof(bytes),4,2,12,AHV_YUYV,&s));
    assert(s.luma_sum==700 && s.mean_milli==87500);
    memset(bytes,0,sizeof(bytes));assert(ahv_frame_stats(bytes,sizeof(bytes),4,2,12,AHV_UYVY,&s)==AHV_CAPTURE_FLAT);
    memset(bytes,0xa5,sizeof(bytes));assert(ahv_frame_stats(bytes,sizeof(bytes),4,2,12,AHV_UYVY,&s)==AHV_CAPTURE_FLAT && s.unchanged_rows==2);
    assert(ahv_frame_stats(bytes,15,4,2,8,AHV_UYVY,&s)==AHV_CAPTURE_ARGUMENT);
    assert(ahv_frame_stats(bytes,sizeof(bytes),3,2,8,AHV_UYVY,&s)==AHV_CAPTURE_ARGUMENT);
    assert(ahv_frame_stats(NULL,0,4,2,8,AHV_UYVY,&s)==AHV_CAPTURE_ARGUMENT);
    assert(ahv_frame_stats(bytes,sizeof(bytes),4,2,8,AHV_UYVY,NULL)==AHV_CAPTURE_ARGUMENT);
}
static int sample(void *p,const AhvCapturePlan *plan,const AhvStreamSample *s)
{
    Fake *f=p;
    assert(f->sensor[0x3008]==2 && !f->csi[0] && !f->csi[2]);
    assert(s->index==f->samples && plan->width==640);
    assert(s->diagnostics_valid && s->stats.mean_milli==(f->flat ? 0u : 127500u));
    assert(s->flat==(int)f->flat && s->exposure_lines==100 && s->gain16==32);
    assert(s->manual_flags==0xa3 && s->vertical_total==1080);
    assert(s->index==0 || s->warmup_complete);
    ++f->samples;
    return f->abort_sample ? AHV_CAPTURE_SENSOR : 0;
}
static int fast_sample(void *p,const AhvCapturePlan *plan,const AhvStreamSample *s)
{
    Fake *f=p;
    if(s->diagnostics_valid){++f->diagnostics;return sample(p,plan,s);}
    assert(s->index==f->samples && !s->stats.samples && !s->gain16);
    assert(f->sensor[0x3008]==2 && !f->csi[0] && !f->csi[2]);
    ++f->samples;return 0;
}
static int slow_sample(void *p,const AhvCapturePlan *plan,const AhvStreamSample *s)
{
    int rc=sample(p,plan,s);
    ((Fake *)p)->time+=1440000000u;
    return rc;
}
static void stream_tests(void)
{
    static Fake f;AhvCaptureResult r;
    for (unsigned flat=0;flat<2;++flat) {
        init(&f,640,480,AHV_UYVY);f.streaming=1;f.flat=flat;
        f.sensor[0x3501]=6;f.sensor[0x3502]=0x40;f.sensor[0x350b]=32;
        f.sensor[0x380e]=4;f.sensor[0x380f]=0x38;
        AhvCapturePlan p=plan(&f);AhvCaptureIO io={&f,cr,cw,sr,sw,rr,rw,counter,delay,dma_sync};
        AhvStreamPlan stream={500,6,500,&f,sample,0};
        assert(!ahv_camera_stream(&io,&p,&stream,&r));restored(&f,&r);
        assert(f.samples==6 && r.stream_samples==6 && f.sensor_starts==1);
        assert(r.guard_ok && r.sensor_standby && f.dma_to_cpu==7 && f.dma_to_device==6);
    }
    init(&f,640,480,AHV_UYVY);f.streaming=1;f.abort_sample=1;
    f.sensor[0x3501]=6;f.sensor[0x3502]=0x40;f.sensor[0x350b]=32;
    f.sensor[0x380e]=4;f.sensor[0x380f]=0x38;
    AhvCapturePlan p=plan(&f);AhvCaptureIO io={&f,cr,cw,sr,sw,rr,rw,counter,delay,dma_sync};
    AhvStreamPlan stream={500,6,500,&f,sample,0};
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_SENSOR);restored(&f,&r);
    stream.sample_count=513;
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_ARGUMENT);
    assert(ahv_camera_stream(&io,&p,NULL,&r)==AHV_CAPTURE_ARGUMENT);
    /* A slow callback cannot silently extend the bounded sensor stream. */
    init(&f,640,480,AHV_UYVY);f.streaming=1;
    f.sensor[0x3501]=6;f.sensor[0x3502]=0x40;f.sensor[0x350b]=32;
    f.sensor[0x380e]=4;f.sensor[0x380f]=0x38;
    stream=(AhvStreamPlan){500,6,500,&f,slow_sample,0};
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_TIMEOUT);
    restored(&f,&r);assert(f.samples==1 && r.stream_samples==1 && f.sensor_starts==1);
    init(&f,640,480,AHV_UYVY);f.streaming=1;f.corrupt_guard=1;
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_GUARD);
    restored(&f,&r);assert(!f.samples);
    init(&f,640,480,AHV_UYVY);f.streaming=1;
    f.sensor[0x3501]=6;f.sensor[0x3502]=0x40;f.sensor[0x350b]=32;
    f.sensor[0x380e]=4;f.sensor[0x380f]=0x38;
    stream=(AhvStreamPlan){500,34,50,&f,fast_sample,16};
    assert(!ahv_camera_stream(&io,&p,&stream,&r));restored(&f,&r);
    assert(f.samples==34 && f.diagnostics==4 && r.stats.samples==640u*480u);
    assert(r.stats.mean_milli==127500u && f.sensor_starts==1);
    stream.diagnostics_period=33;
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_ARGUMENT);
    init(&f,640,480,AHV_UYVY);f.streaming=1;f.poison_after=1;
    f.sensor[0x3501]=6;f.sensor[0x3502]=0x40;f.sensor[0x350b]=32;
    f.sensor[0x380e]=4;f.sensor[0x380f]=0x38;stream.diagnostics_period=16;
    assert(ahv_camera_stream(&io,&p,&stream,&r)==AHV_CAPTURE_FLAT);
    restored(&f,&r);assert(f.samples==1 && f.diagnostics==1);
}
int main(void)
{
    stats_tests();stream_tests();orientation_tests();static Fake f;AhvCaptureResult r;AhvCapturePlan p;
    for (unsigned fmt=0;fmt<2;++fmt) {
        init(&f,640,480,fmt);p=plan(&f);assert(!run(&f,&p,&r));restored(&f,&r);
        assert(r.done && r.guard_ok && r.csi_idle && r.sensor_standby);
        assert(r.dma_device_synced && r.dma_cpu_synced && f.dma_to_cpu==1);
        assert(r.sync_events==1 && r.frame_done_events==2 && r.startup_done_events==1);
        assert(r.stats.luma_min==0 && r.stats.luma_max==255 && r.stats.mean_milli==127500);
        assert(f.sensor[0x3503]==0xa3);
    }
    init(&f,320,240,AHV_UYVY);p=plan(&f);assert(!run(&f,&p,&r));restored(&f,&r);
    /* Hardware showed VS then empty FD within 6996 counter ticks. */
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.split_startup=1;
    assert(!run(&f,&p,&r));restored(&f,&r);
    assert(r.frame_done_events==2 && r.startup_done_events==1 && f.filled);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.never_done=1;assert(run(&f,&p,&r)==AHV_CAPTURE_TIMEOUT && !r.done);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.never_sync=1;
    assert(run(&f,&p,&r)==AHV_CAPTURE_TIMEOUT && !r.done && !r.sync_events);
    restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.never_done=f.time_stopped=1;assert(run(&f,&p,&r)==AHV_CAPTURE_TIMEOUT);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.overflow=1;assert(run(&f,&p,&r)==AHV_CAPTURE_OVERFLOW);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.flat=1;assert(run(&f,&p,&r)==AHV_CAPTURE_FLAT);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.corrupt_guard=1;assert(run(&f,&p,&r)==AHV_CAPTURE_GUARD);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.fail_write=1;assert(run(&f,&p,&r)==AHV_CAPTURE_SENSOR && r.failed_sensor_register==0x3503);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.read_mismatch=1;assert(run(&f,&p,&r)==AHV_CAPTURE_SENSOR);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.sensor[0x503d]=0x80;assert(run(&f,&p,&r)==AHV_CAPTURE_SENSOR);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.delay_fail=1;assert(run(&f,&p,&r)==AHV_CAPTURE_TIMEOUT);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.csi[0]=f.original_csi[0]=1;assert(run(&f,&p,&r)==AHV_CAPTURE_BUSY);restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.ccu[0x28/4]=0;assert(run(&f,&p,&r)==AHV_CAPTURE_CLOCK && !f.writes);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.idle_stuck=1;assert(run(&f,&p,&r)==AHV_CAPTURE_RESTORE && !r.restored);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.restore_fail=1;assert(run(&f,&p,&r)==AHV_CAPTURE_RESTORE && !r.restored);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.fail_sync_device=1;
    assert(run(&f,&p,&r)==AHV_CAPTURE_DMA_SYNC && !f.writes && !r.dma_device_synced);
    init(&f,640,480,AHV_UYVY);p=plan(&f);f.fail_sync_cpu=1;
    assert(run(&f,&p,&r)==AHV_CAPTURE_DMA_SYNC && r.done && !r.dma_cpu_synced);
    restored(&f,&r);
    init(&f,640,480,AHV_UYVY);p=plan(&f);p.dma_physical=0x58000000;assert(run(&f,&p,&r)==AHV_CAPTURE_ARGUMENT && !f.writes);
    AhvSensorSetting bad={0x3100,0x21,0,0};p=plan(&f);p.settings=&bad;p.setting_count=1;
    assert(run(&f,&p,&r)==AHV_CAPTURE_ARGUMENT && !f.writes);
    puts("CAMERA_CAPTURE_SYNTHETIC_PASS");return 0;
}
