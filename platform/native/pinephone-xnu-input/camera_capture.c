/* SPDX-License-Identifier: MIT */
/* Original bounded receiver and statistics. Register facts: chapter 96.
 * Sensor tables are caller-supplied, separately attributed private inputs. */
#include "camera_capture.h"
#include "camera_capture_internal.h"
#include "camera_crc32.h"
#include <stddef.h>
int ahv_frame_stats(const volatile uint8_t *frame, size_t bytes,
                    uint32_t width, uint32_t height, uint32_t stride,
                    uint32_t format, AhvFrameStats *s)
{
    if (!s) return AHV_CAPTURE_ARGUMENT;
    *s = (AhvFrameStats){0};
    if (!frame || !width || width > 640 || (width & 1) || !height ||
        height > 480 || stride < width * 2 || stride > 4096 ||
        bytes < (size_t)stride * height || format > AHV_UYVY)
        return AHV_CAPTURE_ARGUMENT;
    s->width = width; s->height = height; s->stride = stride; s->format = format;
    s->samples = width * height; s->luma_min = 255;
    uint32_t crc = 0xffffffffu;
    for (uint32_t row = 0; row < height; ++row) {
        uint32_t changed = 0;
        for (uint32_t x = 0; x < width * 2; ++x) {
            uint8_t v = frame[row * stride + x];
            changed |= v != 0xa5;
            crc = ahv_camera_crc_byte(crc,v);
            if ((x & 1u) == format) {
                if (v < s->luma_min) s->luma_min = v;
                if (v > s->luma_max) s->luma_max = v;
                s->luma_sum += v; ++s->histogram[v >> 5];
            }
        }
        s->unchanged_rows += !changed;
    }
    s->crc32 = crc ^ 0xffffffffu;
    s->mean_milli = (s->luma_sum / s->samples) * 1000u +
                    ((s->luma_sum % s->samples) * 1000u) / s->samples;
    return s->luma_min == s->luma_max || s->unchanged_rows ?
           AHV_CAPTURE_FLAT : 0;
}
static const uint32_t ccu_regs[] = {0x64, 0x100, 0x134, 0x2c4, 0x890, 0x894};
static const uint32_t ccu_masks[] = {0x100, 2, 0x870f0000, 0x100,
                                    0x77777707, 0x7777};
static const uint32_t ccu_values[] = {0x100, 2, 0x80010000, 0x100,
                                     0x22222202, 0x2222};
static const uint32_t csi_regs[] = {0,4,8,0x44,0x4c,0x50,0x58,0x60,0x70,
                                   0x80,0x84,0x88};
static void cmask(const AhvCaptureIO *io, unsigned n, uint32_t value)
{
    uint32_t reg = ccu_regs[n], mask = ccu_masks[n];
    io->ccu_write(io->context, reg,
                 (io->ccu_read(io->context, reg) & ~mask) | (value & mask));
}
int ahv_capture_setting(const AhvCaptureIO *io, const AhvSensorSetting *p,
                   AhvCaptureResult *r)
{
    uint8_t value = p->value, old;
    r->failed_sensor_register = p->reg;
    if (p->mask) {
        if (io->sensor_read(io->context, p->reg, &old)) return AHV_CAPTURE_SENSOR;
        value = (old & ~p->mask) | (value & p->mask);
    }
    if (io->sensor_write(io->context, p->reg, value)) return AHV_CAPTURE_SENSOR;
    ++r->sensor_writes;
    /* Millisecond slices keep long table waits within the native delay bound. */
    for (uint32_t n = 0; n < p->delay_ms; ++n)
        if (!io->delay(io->context, 24000)) return AHV_CAPTURE_TIMEOUT;
    r->failed_sensor_register = 0;
    return 0;
}
static int guard(const volatile uint8_t *p)
{
    for (uint32_t n = 0; n < 4096; ++n) if (p[n] != 0xa5) return 0;
    return 1;
}
static int changed_rows(const AhvCapturePlan *p)
{
    /* Stop at the first changed byte of each row. A completely poisoned row
     * is rejected exactly as in the full statistics pass. */
    for (uint32_t row=0;row<p->height;++row) {
        uint32_t x=0;
        while (x<p->width*2u && p->frame[row*p->width*2u+x]==0xa5) ++x;
        if (x==p->width*2u) return 0;
    }
    return 1;
}
int ahv_capture_sensor_matches(const AhvCaptureIO *io, const AhvCapturePlan *p,
                          AhvCaptureResult *r)
{
    const uint16_t reg[] = {0x3808,0x3809,0x380a,0x380b,0x4300,0x503d};
    const uint8_t expected[] = {(uint8_t)(p->width >> 8),(uint8_t)p->width,
        (uint8_t)(p->height >> 8),(uint8_t)p->height,
        p->format == AHV_UYVY ? 0x3f : 0x30,0};
    for (unsigned n = 0; n < sizeof(reg)/sizeof(reg[0]); ++n) {
        uint8_t value;
        r->failed_sensor_register = reg[n];
        if (io->sensor_read(io->context, reg[n], &value) ||
            (n == 5 ? value & 0x80 : value != expected[n]))
            return AHV_CAPTURE_SENSOR;
    }
    /* Verify final scan-order registers before starting DMA. Accumulate the
     * table's known bits, including masked updates that preserve binning. */
    for (uint16_t address=0x3820;address<=0x3821;++address) {
        uint8_t known=0,wanted=0,value;
        for (uint32_t n=0;n<p->setting_count;++n) {
            const AhvSensorSetting *s=&p->settings[n];
            if (s->reg!=address) continue;
            uint8_t mask=s->mask ? s->mask : 255;
            wanted=(wanted&~mask)|(s->value&mask);known|=mask;
        }
        r->failed_sensor_register=address;
        if (io->sensor_read(io->context,address,&value) ||
            (value&known)!=(wanted&known)) return AHV_CAPTURE_SENSOR;
        if (address==0x3820) r->sensor_flip_register=value;
        else r->sensor_mirror_register=value;
    }
    r->orientation_verified=1;
    r->failed_sensor_register = 0;
    return 0;
}
static int idle(const AhvCaptureIO *io)
{
    uint64_t start = io->counter(io->context);
    for (uint32_t n = 0; n < 100000u; ++n) {
        if (!(io->csi_read(io->context,0x6c) & 3u)) return 1;
        if (io->counter(io->context) - start >= 240000u) break;
    }
    return 0;
}
int ahv_capture_exposure(const AhvCaptureIO *io, AhvStreamSample *s)
{
    /* OV5640 mainline get_exposure/get_gain: shutter in 1/16 line units,
     * real gain in sixteenths. Registers are diagnostic reads only. */
    const uint16_t regs[] = {0x3500,0x3501,0x3502,0x350a,0x350b,
                            0x3503,0x56a1,0x380e,0x380f};
    uint8_t v[9];
    for (unsigned n = 0; n < 9; ++n)
        if (io->sensor_read(io->context,regs[n],&v[n])) return AHV_CAPTURE_SENSOR;
    s->exposure_lines = (((v[0] & 15u) << 16) | (v[1] << 8) | v[2]) >> 4;
    s->gain16 = ((v[3] << 8) | v[4]) & 1023u;
    s->manual_flags = v[5]; s->ae_average = v[6];
    s->vertical_total = (v[7] << 8) | v[8];
    return 0;
}
static int capture(const AhvCaptureIO *io, const AhvCapturePlan *p,
                   const AhvStreamPlan *stream, AhvCaptureResult *r)
{
    if (!r) return AHV_CAPTURE_ARGUMENT;
    *r = (AhvCaptureResult){.error = AHV_CAPTURE_ARGUMENT};
    if (!io || !p || !io->ccu_read || !io->ccu_write || !io->csi_read ||
        !io->csi_write || !io->sensor_read || !io->sensor_write || !io->counter ||
        !io->delay || !io->dma_sync || !p->frame || !p->settings || !p->setting_count ||
        p->setting_count > 512 || p->format > AHV_UYVY ||
        !((p->width == 640 && p->height == 480) ||
          (p->width == 320 && p->height == 240)) ||
        p->frame_bytes != p->width * p->height * 2u ||
        (p->dma_physical & 4095) || p->dma_physical < 0x59001000 ||
        p->dma_physical > 0x59100000 - p->frame_bytes - 4096)
        return r->error;
    if (stream && (!stream->sample || !stream->sample_count ||
        stream->sample_count > 512 || stream->warmup_ms > 2000 ||
        stream->diagnostics_period > 32 ||
        stream->period_ms < 50 || stream->period_ms > 1000 ||
        stream->sample_count * stream->period_ms > 60000)) return r->error;
    for (uint32_t n = 0; n < p->setting_count; ++n) {
        const AhvSensorSetting *q = &p->settings[n];
        if (q->reg < 0x3000 || q->reg > 0x5fff || q->reg == 0x3100 ||
            q->delay_ms > 500 || (q->reg == 0x3008 && (q->value != 0x42 || q->mask)))
            return r->error;
    }
    r->stage = 1;
    uint32_t pll = io->ccu_read(io->context, 0x28);
    uint32_t rate = (24000000u * (((pll >> 8) & 31u) + 1u) *
                                (((pll >> 4) & 3u) + 1u)) / 2u;
    if ((pll & 0x90000000u) != 0x90000000u || rate != 600000000u)
        return r->error = AHV_CAPTURE_CLOCK;
    r->csi_clock_hz = rate / 2u;
    if (io->dma_sync(io->context,0)) return r->error = AHV_CAPTURE_DMA_SYNC;
    r->dma_device_synced = 1;
    uint32_t saved_ccu[6], saved_csi[12];
    for (unsigned n = 0; n < 6; ++n)
        saved_ccu[n] = io->ccu_read(io->context, ccu_regs[n]);
    for (unsigned n = 0; n < 4; ++n) cmask(io,n,ccu_values[n]);
    int rc = AHV_CAPTURE_CLOCK;
    int touched = 0, sensor_touched = 0;
    for (unsigned n = 0; n < 4; ++n)
        if ((io->ccu_read(io->context,ccu_regs[n]) & ccu_masks[n]) !=
            (ccu_values[n] & ccu_masks[n])) goto restore_ccu;
    for (unsigned n = 0; n < 12; ++n)
        saved_csi[n] = io->csi_read(io->context, csi_regs[n]);
    rc = AHV_CAPTURE_BUSY;
    if ((saved_csi[0] & 1u) || (saved_csi[2] & 3u) || saved_csi[8]) goto restore;
    r->stage = 2;
    for (uint32_t n = 0; n < p->setting_count; ++n) {
        sensor_touched = 1; rc = ahv_capture_setting(io, &p->settings[n], r);
        if (rc) goto restore;
    }
    rc = ahv_capture_sensor_matches(io,p,r); if (rc) goto restore;
    for (unsigned n = 4; n < 6; ++n) cmask(io,n,ccu_values[n]);
    touched = 1; r->stage = 3;
    io->csi_write(io->context,0x70,0); /* bounded status poll */
    io->csi_write(io->context,0x74,0xff); /* W1C stale status */
    io->csi_write(io->context,0x44,0x800u | (p->format ? 0x200u : 0u));
    io->csi_write(io->context,4,0x50000); /* low VSYNC, high HREF, rising PCLK */
    io->csi_write(io->context,0x4c,0);
    /* Mainline's global sunxi_mbus notifier installs the CPU-DRAM offset
     * even for the sibling A64 CSI DT node. FIFO addresses are MBUS words. */
    uint32_t dma_word = (p->dma_physical - 0x40000000u) >> 2;
    for (unsigned n = 0; n < 3; ++n)
        io->csi_write(io->context,0x50 + n * 8,dma_word);
    io->csi_write(io->context,0x80,(p->width * 2u) << 16);
    io->csi_write(io->context,0x84,p->height << 16);
    io->csi_write(io->context,0x88,p->width * 2u);
    io->csi_write(io->context,0,(saved_csi[0] & ~1u) | 1u);
    io->csi_write(io->context,8,(saved_csi[2] & ~3u) | 2u);
    sensor_touched = 1;
    AhvSensorSetting start_sensor = {0x3008,0x02,0,0};
    rc = ahv_capture_setting(io,&start_sensor,r); if (rc) goto restore;
    r->stage = 4;
    uint64_t stream_start = io->counter(io->context);
    uint32_t count = stream ? stream->sample_count : 1;
    for (uint32_t index = 0; index < count; ++index) {
    if(stream && io->counter(io->context)-stream_start>=1440000000u){
        rc=AHV_CAPTURE_TIMEOUT;break;
    }
    uint64_t start = io->counter(io->context);
    int synchronized = 0;
    uint32_t local_done = 0;
    r->done = 0;
    rc = AHV_CAPTURE_TIMEOUT;
    for (uint32_t n = 0; n < 10000000u; ++n) {
        r->status = io->csi_read(io->context,0x74);
        uint64_t elapsed = io->counter(io->context) - start;
        r->waited_ticks = elapsed > 0xffffffffu ? 0xffffffffu : (uint32_t)elapsed;
        if (r->status & 0x7cu) { rc = AHV_CAPTURE_OVERFLOW; break; }
        /* Mainline promotes pending/current buffers at VS and does not return
         * the first buffer until a later sync. Ignore the first FD, including
         * when its startup VS was observed in a separate status read. */
        if (r->status & 2u) {
            ++r->frame_done_events;
            ++local_done;
            if (synchronized && local_done > 1u) {
                r->done = 1; rc = 0; break;
            }
            ++r->startup_done_events;
        }
        if (r->status & 0x80u) { ++r->sync_events; synchronized = 1; }
        if (r->status) io->csi_write(io->context,0x74,r->status);
        if (elapsed >= 48000000u) break;
    }
    if (rc || !stream) break;
    /* Keep AEC/AGC running in the sensor, but remove DMA ownership before
     * touching pixels. Restarting the receiver discards its startup FD. */
    io->csi_write(io->context,8,saved_csi[2] & ~3u);
    io->csi_write(io->context,0,saved_csi[0] & ~1u);
    if (!idle(io)) { rc = AHV_CAPTURE_RESTORE; break; }
    if (io->dma_sync(io->context,1)) { rc = AHV_CAPTURE_DMA_SYNC; break; }
    r->guard_ok = guard(p->frame - 4096) && guard(p->frame + p->frame_bytes);
    if (!r->guard_ok) { rc = AHV_CAPTURE_GUARD; break; }
    AhvStreamSample s = {.index = index};
    uint32_t diagnostics_period=stream->diagnostics_period ? stream->diagnostics_period : 1;
    if (index%diagnostics_period==0 || index+1==count) {
    rc = ahv_frame_stats(p->frame,p->frame_bytes,p->width,p->height,
                         p->width*2u,p->format,&s.stats);
    /* An occluded lens may be uniform black. Untouched poison is still a
     * failed transfer; flat images are logged, never called exposed frames. */
    if (rc == AHV_CAPTURE_FLAT && !s.stats.unchanged_rows) { s.flat = 1; rc = 0; }
    if (rc) break;
    rc = ahv_capture_exposure(io,&s); if (rc) break;
    s.diagnostics_valid=1;
    r->stats=s.stats;
    } else if (!changed_rows(p)) { rc=AHV_CAPTURE_FLAT;break; }
    uint64_t elapsed = io->counter(io->context) - stream_start;
    s.elapsed_ticks = elapsed > UINT32_MAX ? UINT32_MAX : (uint32_t)elapsed;
    s.warmup_complete = elapsed >= (uint64_t)stream->warmup_ms * 24000u;
    r->stream_ticks = s.elapsed_ticks;
    rc = stream->sample(stream->context,p,&s); if (rc) break;
    ++r->stream_samples;
    if (index + 1 == count) break;
    uint64_t target = (uint64_t)(index + 1) * stream->period_ms * 24000u;
    if (target < (uint64_t)stream->warmup_ms * 24000u)
        target = (uint64_t)stream->warmup_ms * 24000u;
    /* Time and iteration bounds also reject a stopped counter. */
    for (uint32_t n = 0; n < 2000u; ++n) {
        if (io->counter(io->context) - stream_start >= target) break;
        if (!io->delay(io->context,24000)) { rc = AHV_CAPTURE_TIMEOUT; break; }
        if (n == 1999u) rc = AHV_CAPTURE_TIMEOUT;
    }
    if (rc) break;
    if (io->dma_sync(io->context,0)) { rc = AHV_CAPTURE_DMA_SYNC; break; }
    io->csi_write(io->context,0x74,0xff);
    io->csi_write(io->context,0,(saved_csi[0] & ~1u) | 1u);
    io->csi_write(io->context,8,(saved_csi[2] & ~3u) | 2u);
    }
restore:
    if (touched) {
        io->csi_write(io->context,8,saved_csi[2] & ~3u);
        io->csi_write(io->context,0,saved_csi[0] & ~1u);
        io->csi_write(io->context,0x70,0);
        io->csi_write(io->context,0x74,0xff);
    }
    if (sensor_touched) {
        uint8_t check;
        if (io->sensor_write(io->context,0x3008,0x42) ||
            io->sensor_read(io->context,0x3008,&check) || check != 0x42)
            r->restore_error = AHV_CAPTURE_RESTORE;
        else r->sensor_standby = 1;
    }
    if (touched) {
        r->csi_idle = idle(io);
        if (!r->csi_idle) r->restore_error = AHV_CAPTURE_RESTORE;
        for (unsigned n = 1; n < 12; ++n)
            io->csi_write(io->context,csi_regs[n],saved_csi[n]);
        io->csi_write(io->context,0,saved_csi[0]);
        for (unsigned n = 0; n < 12; ++n)
            if (io->csi_read(io->context,csi_regs[n]) != saved_csi[n])
                r->restore_error = AHV_CAPTURE_RESTORE;
    }
restore_ccu:
    /* Pads, reset, mod/RAM/bus gates; retain Gate 0's separate MCLK bits. */
    for (int n = 5; n >= 0; --n) cmask(io,(unsigned)n,saved_ccu[n]);
    for (unsigned n = 0; n < 6; ++n)
        if ((io->ccu_read(io->context,ccu_regs[n]) & ccu_masks[n]) !=
            (saved_ccu[n] & ccu_masks[n])) r->restore_error = AHV_CAPTURE_RESTORE;
    r->restored = !r->restore_error;
    if (io->dma_sync(io->context,1)) rc = AHV_CAPTURE_DMA_SYNC;
    else r->dma_cpu_synced = 1;
    if (!rc && r->done && !stream) {
        r->guard_ok = guard(p->frame - 4096) && guard(p->frame + p->frame_bytes);
        if (!r->guard_ok) rc = AHV_CAPTURE_GUARD;
        else { r->stage = 5; rc = ahv_frame_stats(p->frame,p->frame_bytes,
                    p->width,p->height,p->width*2u,p->format,&r->stats); }
    }
    if (r->restore_error) rc = r->restore_error;
    return r->error = rc;
}
int ahv_camera_capture(const AhvCaptureIO *io, const AhvCapturePlan *p,
                       AhvCaptureResult *r)
{
    return capture(io,p,NULL,r);
}
int ahv_camera_stream(const AhvCaptureIO *io, const AhvCapturePlan *p,
                       const AhvStreamPlan *stream, AhvCaptureResult *r)
{
    if (!stream) {
        if (r) *r = (AhvCaptureResult){.error = AHV_CAPTURE_ARGUMENT};
        return AHV_CAPTURE_ARGUMENT;
    }
    return capture(io,p,stream,r);
}
