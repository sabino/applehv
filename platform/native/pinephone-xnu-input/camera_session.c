/* SPDX-License-Identifier: MIT */
#include "camera_session.h"
#include "camera_capture_internal.h"

static const uint32_t ccu_regs[] = {0x64,0x100,0x134,0x2c4,0x890,0x894};
static const uint32_t ccu_masks[] = {0x100,2,0x870f0000,0x100,0x77777707,0x7777};
static const uint32_t ccu_values[] = {0x100,2,0x80010000,0x100,0x22222202,0x2222};
static const uint32_t csi_regs[] = {0,4,8,0x44,0x4c,0x50,0x58,0x60,0x70,0x80,0x84,0x88};

static void cmask(AhvCameraSession *s, unsigned n, uint32_t value)
{
    s->io.ccu_write(s->io.context,ccu_regs[n],
        (s->io.ccu_read(s->io.context,ccu_regs[n]) & ~ccu_masks[n]) |
        (value & ccu_masks[n]));
}
static int guard(const volatile uint8_t *p)
{
    for (uint32_t i=0;i<4096;++i) if (p[i]!=0xa5) return 0;
    return 1;
}
static int guards(const AhvCameraSession *s, unsigned index)
{
    const volatile uint8_t *p=s->plan.buffers[index].frame;
    return guard(p-4096) && guard(p+s->plan.sensor.frame_bytes);
}
static int idle(AhvCameraSession *s)
{
    uint64_t start=s->io.counter(s->io.context);
    for (uint32_t i=0;i<100000;++i) {
        if (!(s->io.csi_read(s->io.context,0x6c)&3)) return 1;
        if (s->io.counter(s->io.context)-start>=240000) break;
    }
    return 0;
}
static int valid(const AhvCaptureIO *io, const AhvCameraSessionPlan *p)
{
    if (!io || !p || !io->ccu_read || !io->ccu_write || !io->csi_read ||
        !io->csi_write || !io->sensor_read || !io->sensor_write || !io->counter ||
        !io->delay || !p->buffer_sync) return 0;
    const AhvCapturePlan *c=&p->sensor;
    if (!((c->width==640 && c->height==480) || (c->width==320 && c->height==240)) ||
        c->format>AHV_UYVY || c->frame_bytes!=c->width*c->height*2 ||
        !c->settings || !c->setting_count || c->setting_count>512 ||
        c->frame!=p->buffers[0].frame || c->dma_physical!=p->buffers[0].dma_physical)
        return 0;
    for (uint32_t i=0;i<c->setting_count;++i) {
        const AhvSensorSetting *q=&c->settings[i];
        if (q->reg<0x3000 || q->reg>0x5fff || q->reg==0x3100 ||
            q->delay_ms>500 || (q->reg==0x3008 && (q->value!=0x42 || q->mask)))
            return 0;
    }
    for (uint32_t i=0;i<AHV_CAMERA_RING_BUFFERS;++i) {
        uintptr_t v=(uintptr_t)p->buffers[i].frame;
        uint32_t a=p->buffers[i].dma_physical;
        if (v<4096 || (v&63) || v>UINTPTR_MAX-c->frame_bytes-4096 ||
            (a&4095) || a<0x59001000 || a>0x59300000-c->frame_bytes-4096) return 0;
        for (uint32_t j=0;j<i;++j) {
            uintptr_t other=(uintptr_t)p->buffers[j].frame;
            uint32_t physical=p->buffers[j].dma_physical;
            if ((v-4096<other+c->frame_bytes+4096 && other-4096<v+c->frame_bytes+4096) ||
                (a-4096<physical+c->frame_bytes+4096 && physical-4096<a+c->frame_bytes+4096))
                return 0;
        }
    }
    return 1;
}
int ahv_camera_session_end(AhvCameraSession *s)
{
    if (!s) return AHV_CAPTURE_ARGUMENT;
    if (!s->active) return s->result.error;
    s->active=0;
    AhvCaptureIO *io=&s->io;
    AhvCaptureResult *r=&s->result;
    if (s->receiver_touched) {
        io->csi_write(io->context,8,s->saved_csi[2]&~3u);
        io->csi_write(io->context,0,s->saved_csi[0]&~1u);
        io->csi_write(io->context,0x70,0);
        io->csi_write(io->context,0x74,0xff);
    }
    if (s->sensor_touched) {
        uint8_t check=0;
        if (io->sensor_write(io->context,0x3008,0x42) ||
            io->sensor_read(io->context,0x3008,&check) || check!=0x42)
            r->restore_error=AHV_CAPTURE_RESTORE;
        else r->sensor_standby=1;
    }
    if (s->receiver_touched) {
        r->csi_idle=idle(s);
        if (!r->csi_idle) r->restore_error=AHV_CAPTURE_RESTORE;
        for (unsigned i=1;i<12;++i) io->csi_write(io->context,csi_regs[i],s->saved_csi[i]);
        io->csi_write(io->context,0,s->saved_csi[0]);
        for (unsigned i=0;i<12;++i)
            if (io->csi_read(io->context,csi_regs[i])!=s->saved_csi[i])
                r->restore_error=AHV_CAPTURE_RESTORE;
        if (r->csi_idle) {
            r->guard_ok=1;
            for (unsigned i=0;i<AHV_CAMERA_RING_BUFFERS;++i) {
                if (s->plan.buffer_sync(io->context,i,1)) r->restore_error=AHV_CAPTURE_DMA_SYNC;
                else if (!guards(s,i)) r->guard_ok=0;
                s->owner[i]=AHV_CAMERA_BUFFER_FREE;
            }
            if (!r->guard_ok) r->error=AHV_CAPTURE_GUARD;
        }
    }
    if (s->clocks_touched) {
        for (int i=5;i>=0;--i) cmask(s,(unsigned)i,s->saved_ccu[i]);
        for (unsigned i=0;i<6;++i)
            if ((io->ccu_read(io->context,ccu_regs[i])&ccu_masks[i])!=
                (s->saved_ccu[i]&ccu_masks[i])) r->restore_error=AHV_CAPTURE_RESTORE;
    }
    r->restored=!r->restore_error;
    if (r->restore_error) r->error=r->restore_error;
    return r->error;
}
static int fail(AhvCameraSession *s, int rc)
{
    s->result.error=rc;
    return ahv_camera_session_end(s);
}
static int queue_free(AhvCameraSession *s)
{
    if (s->pending>=0) return 0;
    for (unsigned i=0;i<AHV_CAMERA_RING_BUFFERS;++i) {
        if (s->owner[i]!=AHV_CAMERA_BUFFER_FREE) continue;
        if (s->plan.buffer_sync(s->io.context,i,0)) return AHV_CAPTURE_DMA_SYNC;
        uint32_t word=(s->plan.buffers[i].dma_physical-0x40000000u)>>2;
        for (unsigned plane=0;plane<3;++plane)
            s->io.csi_write(s->io.context,0x50+plane*8,word);
        s->pending=(int)i;s->owner[i]=AHV_CAMERA_BUFFER_PENDING;
        return 0;
    }
    return 0; /* Current remains exclusively owned by DMA. */
}
int ahv_camera_session_begin(AhvCameraSession *s, const AhvCaptureIO *io,
                              const AhvCameraSessionPlan *p)
{
    if (!s || s->active || !valid(io,p)) return AHV_CAPTURE_ARGUMENT;
    *s=(AhvCameraSession){.io=*io,.plan=*p,.current=-1,.pending=-1};
    for (unsigned i=0;i<AHV_CAMERA_RING_BUFFERS;++i)
        if (!guards(s,i)) return s->result.error=AHV_CAPTURE_GUARD;
    uint32_t pll=io->ccu_read(io->context,0x28);
    uint32_t rate=24000000u*(((pll>>8)&31u)+1u)*(((pll>>4)&3u)+1u)/2u;
    if ((pll&0x90000000u)!=0x90000000u || rate!=600000000u)
        return s->result.error=AHV_CAPTURE_CLOCK;
    s->result.csi_clock_hz=rate/2;s->result.stage=1;
    for (unsigned i=0;i<6;++i) s->saved_ccu[i]=io->ccu_read(io->context,ccu_regs[i]);
    s->active=s->clocks_touched=1;
    for (unsigned i=0;i<4;++i) cmask(s,i,ccu_values[i]);
    for (unsigned i=0;i<4;++i)
        if ((io->ccu_read(io->context,ccu_regs[i])&ccu_masks[i])!=(ccu_values[i]&ccu_masks[i]))
            return fail(s,AHV_CAPTURE_CLOCK);
    for (unsigned i=0;i<12;++i) s->saved_csi[i]=io->csi_read(io->context,csi_regs[i]);
    if ((s->saved_csi[0]&1) || (s->saved_csi[2]&3) || s->saved_csi[8])
        return fail(s,AHV_CAPTURE_BUSY);
    s->result.stage=2;s->sensor_touched=1;
    for (uint32_t i=0;i<p->sensor.setting_count;++i) {
        int rc=ahv_capture_setting(io,&p->sensor.settings[i],&s->result);
        if (rc) return fail(s,rc);
    }
    int rc=ahv_capture_sensor_matches(io,&p->sensor,&s->result);
    if (rc) return fail(s,rc);
    for (unsigned i=4;i<6;++i) cmask(s,i,ccu_values[i]);
    s->result.stage=3;s->receiver_touched=1;
    io->csi_write(io->context,0x70,0);io->csi_write(io->context,0x74,0xff);
    io->csi_write(io->context,0x44,0x800u|(p->sensor.format?0x200u:0));
    io->csi_write(io->context,4,0x50000);io->csi_write(io->context,0x4c,0);
    io->csi_write(io->context,0x80,(p->sensor.width*2u)<<16);
    io->csi_write(io->context,0x84,p->sensor.height<<16);
    io->csi_write(io->context,0x88,p->sensor.width*2u);
    rc=queue_free(s);if (rc) return fail(s,rc);
    io->csi_write(io->context,0,(s->saved_csi[0]&~1u)|1u);
    io->csi_write(io->context,8,(s->saved_csi[2]&~3u)|2u);
    AhvSensorSetting start={0x3008,0x02,0,0};
    rc=ahv_capture_setting(io,&start,&s->result);if (rc) return fail(s,rc);
    s->started_ticks=s->last_progress_ticks=s->last_sync_ticks=io->counter(io->context);
    s->result.stage=4;
    return 0;
}
int ahv_camera_session_poll(AhvCameraSession *s)
{
    if (!s || !s->active) return AHV_CAPTURE_ARGUMENT;
    AhvCaptureIO *io=&s->io;AhvCaptureResult *r=&s->result;
    uint32_t status=io->csi_read(io->context,0x74);r->status=status;
    uint64_t now=io->counter(io->context);
    if (now<s->last_progress_ticks || now-s->last_sync_ticks>=48000000u ||
        now-s->last_progress_ticks>=48000000u)
        return fail(s,AHV_CAPTURE_TIMEOUT);
    if (status&0x7c) return fail(s,AHV_CAPTURE_OVERFLOW);
    /* FD precedes VS when both are pending. The first FD has no current
     * buffer and must never make the initial pending allocation CPU-owned. */
    if (status&2) {
        ++r->frame_done_events;
        if (s->current>=0) { s->current_done=1;s->last_progress_ticks=now; }
        else ++r->startup_done_events;
    }
    if (status&0x80) {
        ++r->sync_events;s->last_sync_ticks=now;
        if (s->pending>=0) {
            if (s->current>=0) {
                unsigned old=(unsigned)s->current;
                if (s->current_done) {
                    s->owner[old]=AHV_CAMERA_BUFFER_READY;
                    s->sequence[old]=++s->next_sequence;
                    s->completed_ticks[old]=now;
                    ++r->stream_samples;r->done=1;s->last_progress_ticks=now;
                } else { s->owner[old]=AHV_CAMERA_BUFFER_FREE;++s->dropped; }
            }
            s->current=s->pending;s->pending=-1;s->current_done=0;
            s->owner[s->current]=AHV_CAMERA_BUFFER_CURRENT;
        }
        /* Queue only after interpreting the observed VS. A newly written
         * address cannot be promoted by this same (possibly stale) event. */
        int rc=queue_free(s);if (rc) return fail(s,rc);
    }
    if (status) io->csi_write(io->context,0x74,status);
    uint64_t ticks=now-s->started_ticks;
    r->stream_ticks=ticks>UINT32_MAX?UINT32_MAX:(uint32_t)ticks;
    return 0;
}
int ahv_camera_session_acquire(AhvCameraSession *s, AhvCapturedFrame *frame)
{
    if (!s || !s->active || !frame) return AHV_CAPTURE_ARGUMENT;
    int latest=-1;
    for (unsigned i=0;i<AHV_CAMERA_RING_BUFFERS;++i)
        if (s->owner[i]==AHV_CAMERA_BUFFER_READY &&
            (latest<0 || s->sequence[i]>s->sequence[latest])) latest=(int)i;
    if (latest<0) return AHV_CAMERA_FRAME_NONE;
    for (unsigned i=0;i<AHV_CAMERA_RING_BUFFERS;++i)
        if ((int)i!=latest && s->owner[i]==AHV_CAMERA_BUFFER_READY) {
            s->owner[i]=AHV_CAMERA_BUFFER_FREE;++s->dropped;
        }
    if (s->plan.buffer_sync(s->io.context,(unsigned)latest,1))
        return fail(s,AHV_CAPTURE_DMA_SYNC);
    if (!guards(s,(unsigned)latest)) return fail(s,AHV_CAPTURE_GUARD);
    const AhvCapturePlan *c=&s->plan.sensor;
    const volatile uint8_t *pixels=s->plan.buffers[latest].frame;
    for (uint32_t row=0;row<c->height;++row) {
        uint32_t x=0;
        while (x<c->width*2 && pixels[row*c->width*2+x]==0xa5) ++x;
        if (x==c->width*2) return fail(s,AHV_CAPTURE_FLAT);
    }
    s->owner[latest]=AHV_CAMERA_BUFFER_CPU;
    *frame=(AhvCapturedFrame){pixels,c->frame_bytes,c->width,c->height,c->width*2,
                              (uint32_t)latest,s->sequence[latest],s->completed_ticks[latest]};
    return 0;
}
int ahv_camera_session_release(AhvCameraSession *s, uint32_t index)
{
    if (!s || !s->active || index>=AHV_CAMERA_RING_BUFFERS ||
        s->owner[index]!=AHV_CAMERA_BUFFER_CPU) return AHV_CAPTURE_ARGUMENT;
    s->owner[index]=AHV_CAMERA_BUFFER_FREE;
    return 0;
}
int ahv_camera_session_sample(AhvCameraSession *s, const AhvCapturedFrame *f,
                               AhvStreamSample *sample)
{
    if (!s || !s->active || !f || !sample || f->index>=AHV_CAMERA_RING_BUFFERS ||
        s->owner[f->index]!=AHV_CAMERA_BUFFER_CPU ||
        f->pixels!=s->plan.buffers[f->index].frame ||
        f->sequence!=s->sequence[f->index]) return AHV_CAPTURE_ARGUMENT;
    *sample=(AhvStreamSample){.index=f->sequence,.elapsed_ticks=s->result.stream_ticks};
    const AhvCapturePlan *c=&s->plan.sensor;
    int rc=ahv_frame_stats(f->pixels,c->frame_bytes,c->width,c->height,c->width*2,
                            c->format,&sample->stats);
    if (rc==AHV_CAPTURE_FLAT && !sample->stats.unchanged_rows) { sample->flat=1;rc=0; }
    if (!rc) rc=ahv_capture_exposure(&s->io,sample);
    if (!rc) { sample->diagnostics_valid=1;s->result.stats=sample->stats; }
    return rc;
}
