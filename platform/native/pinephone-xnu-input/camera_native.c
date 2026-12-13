/* SPDX-License-Identifier: MIT */
/* Original camera Gate 0 wrapper. Only passed mapper/RSB/print bindings are
 * used; the caller must review placement and execute it from thread context. */
#include "camera_gate0.h"
#include "camera_counter.h"
#include <stddef.h>
#ifdef AHV_CAMERA_APP_BACKEND
#include "camera_backend.h"
#endif
#ifdef AHV_CAMERA_THUMBNAIL
#include "camera_thumbnail.h"
static unsigned thumbnail_done;
#endif


#ifdef AHV_CAMERA_PREVIEW
#include "camera_preview_native.h"
#endif
#if defined(AHV_CAMERA_CAPTURE) || defined(AHV_CAMERA_APP_BACKEND)
#include "camera_capture.h"
extern const AhvSensorSetting ahv_capture_settings[];
extern const uint32_t ahv_capture_setting_count;
extern const uint32_t ahv_capture_width, ahv_capture_height, ahv_capture_format;
extern const uint32_t ahv_stream_warmup_ms, ahv_stream_samples, ahv_stream_period_ms;
static volatile uint32_t *csi_page;
static volatile uint8_t *scratch;
static const AhvCameraIO *powered_io;
#ifdef AHV_CAMERA_CAPTURE
static AhvCaptureResult capture_result;
#endif
static uint32_t armed_csi[9], stopped_csi[4];
#endif
/* Clang lowers large zero initializers to the freestanding ARM ABI helper. */
void __aeabi_memclr4(void *destination, size_t bytes)
{
    volatile uint8_t *p = destination;
    while (bytes--) *p++ = 0;
}
void __aeabi_memclr(void *destination, size_t bytes)
{
    __aeabi_memclr4(destination, bytes);
}
void __aeabi_memclr8(void *destination, size_t bytes)
{
    __aeabi_memclr4(destination, bytes);
}
void __aeabi_memcpy4(void *destination, const void *source, size_t bytes)
{
    volatile uint8_t *out = destination;
    const volatile uint8_t *in = source;
    while (bytes--) *out++ = *in++;
}
void __aeabi_memcpy8(void *destination, const void *source, size_t bytes)
{
    __aeabi_memcpy4(destination, source, bytes);
}
typedef uintptr_t (*MapIO)(uintptr_t, uint32_t);
typedef uintptr_t (*MapDevice)(uintptr_t, uintptr_t, uintptr_t, uint32_t);
typedef void (*Print)(const char *, ...);
static volatile uint32_t *rsb;
static Print kprintf;
static int rsb_byte(uint8_t command, uint8_t reg, uint8_t *value)
{
    /* CPU0 only: the input timer can otherwise overwrite this shared RSB
     * transaction between its command and completion. No sleep or logging
     * inside the bounded transfer; restore the caller's IRQ mask on every exit. */
    uint32_t psr;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(psr) :: "memory");
    int ok = 0;
    if (!rsb || (rsb[0] & 0x80u)) goto done;
    rsb[3] = rsb[3] & 7u;
    rsb[0x2c/4] = command; rsb[0x30/4] = 0x002d0000;
    rsb[0x10/4] = reg;
    if (command == 0x4e) rsb[0x1c/4] = *value;
    rsb[0] = 0x80;
    __asm__ volatile("dsb sy" ::: "memory");
    unsigned tries = 100000;
    while ((rsb[0] & 0x80u) && --tries) {}
    if (!tries) goto done;
    uint32_t status = rsb[3] & 7u; rsb[3] = status;
    if (status != 1) goto done;
    if (command == 0x8b) *value = (uint8_t)rsb[0x1c/4];
    ok = 1;
done:
    __asm__ volatile("dsb sy\n\tmsr cpsr_c, %0" :: "r"(psr) : "memory");
    return ok;
}
static volatile uint32_t *camera_page;
static uint32_t camera_read(void *context, uint32_t reg)
{
    (void)context; return camera_page[reg / 4];
}
static void camera_write(void *context, uint32_t reg, uint32_t value)
{
    (void)context; camera_page[reg / 4] = value;
    __asm__ volatile("dsb sy" ::: "memory");
}
static int camera_pmic_read(void *context, uint8_t reg, uint8_t *value)
{
    (void)context; return rsb_byte(0x8b, reg, value);
}
static int camera_pmic_write(void *context, uint8_t reg, uint8_t value)
{
    (void)context; return rsb_byte(0x4e, reg, &value);
}
static uint64_t raw_camera_counter(void *context)
{
    (void)context; uint32_t lo, hi;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo), "=r"(hi));
    return ((uint64_t)hi << 32) | lo;
}
static AhvCameraCounter counter_state;
static uint64_t camera_counter(void *context)
{
    return ahv_camera_stable_counter(raw_camera_counter,context,&counter_state);
}
static int camera_delay(void *context, uint32_t ticks)
{
    uint64_t start = camera_counter(context);
    /* Software bound also terminates a stopped physical counter. */
    for (unsigned n = 0; n < 5000000; ++n)
        if (camera_counter(context) - start >= ticks) return 1;
    return 0;
}
#if defined(AHV_CAMERA_CAPTURE) || defined(AHV_CAMERA_APP_BACKEND)
static uint32_t csi_read(void *context, uint32_t reg)
{
    (void)context; return csi_page[reg / 4];
}
static void csi_write(void *context, uint32_t reg, uint32_t value)
{
    (void)context;
    if (reg == 8 && !(value & 3u) && (csi_page[8/4] & 2u)) {
        stopped_csi[0] = csi_page[0x6c/4];
        stopped_csi[1] = csi_page[0x98/4];
        stopped_csi[2] = csi_page[0x9c/4];
        stopped_csi[3] = csi_page[0x74/4];
    }
    csi_page[reg / 4] = value;
    __asm__ volatile("dsb sy" ::: "memory");
}
static int sensor_read(void *context, uint16_t reg, uint8_t *value)
{
    (void)context; return ahv_camera_read_register(powered_io,reg,value);
}
static int sensor_write(void *context, uint16_t reg, uint8_t value)
{
    (void)context;
    if (reg == 0x3008 && value == 2) {
        const unsigned offsets[] = {0,8,4,0x44,0x50,0x80,0x84,0x88,0x70};
        for (unsigned n = 0; n < 9; ++n) armed_csi[n] = csi_page[offsets[n]/4];
    }
    return ahv_camera_write_register(powered_io,reg,value);
}
#ifdef AHV_CAMERA_CAPTURE
static int camera_dma_sync(void *context, int cpu)
{
    (void)context; uint32_t midr, ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(midr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    uintptr_t first = (uintptr_t)scratch;
    if (((midr >> 4) & 0xfffu) != 0xd03u || ((ctr >> 16) & 15u) != 4u ||
        !first || (first & 63u) || first > UINTPTR_MAX - 0x100000u) return -1;
    /* Exclusive aligned reservation: poison reaches PoC before DMA; after
     * DMA stops, invalidate only, so stale CPU data cannot overwrite it.
     * Encodings follow A53 CP15 and Linux v7_dma_{flush,inv}_range. */
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t line = first; line < first + 0x100000u; line += 64u) {
        if (cpu) __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(line) : "memory");
        else __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
    return 0;
}
static int capture_operation(const AhvCameraIO *io, void *context)
{
    (void)context; powered_io = io;
    AhvCaptureIO capture_io = {NULL,camera_read,camera_write,csi_read,csi_write,
                              sensor_read,sensor_write,camera_counter,camera_delay,
                              camera_dma_sync};
    AhvCapturePlan plan = {ahv_capture_width,ahv_capture_height,ahv_capture_format,
        0x59001000,ahv_capture_width*ahv_capture_height*2u,scratch+4096,
        ahv_capture_settings,ahv_capture_setting_count};
    kprintf("AppleHV camera capture: identity=5640 configuring width=%u height=%u "
            "format=%s settings=%u dma=59001000 timeout_ms=2000\n",
            plan.width,plan.height,plan.format ? "UYVY" : "YUYV",plan.setting_count);
    int rc;
    if (ahv_stream_samples) {
        extern int ahv_native_stream_sample(void *, const AhvCapturePlan *,
                                            const AhvStreamSample *);
        AhvStreamPlan stream = {ahv_stream_warmup_ms,ahv_stream_samples,
            ahv_stream_period_ms,NULL,ahv_native_stream_sample,1};
#ifdef AHV_CAMERA_PREVIEW
        stream.diagnostics_period=16;
#endif
        rc = ahv_camera_stream(&capture_io,&plan,&stream,&capture_result);
    } else rc = ahv_camera_capture(&capture_io,&plan,&capture_result);
    kprintf("AppleHV camera orientation: flip3820=%02x mirror3821=%02x checked_before_stream=%u\n",
            capture_result.sensor_flip_register,capture_result.sensor_mirror_register,
            capture_result.orientation_verified);
    __asm__ volatile("dsb sy" ::: "memory");
    return rc;
}
int ahv_native_stream_sample(void *context, const AhvCapturePlan *plan,
                             const AhvStreamSample *s)
{
    (void)context; (void)plan;
    if(s->diagnostics_valid){
    kprintf("AppleHV camera sample: n=%u ticks=%u warm=%u min=%u max=%u "
            "mean_milli=%u crc32=%08x shutter_lines=%u gain16=%u manual=%02x "
            "ae_average=%u vts=%u flat=%u\n",s->index,s->elapsed_ticks,
            s->warmup_complete,s->stats.luma_min,s->stats.luma_max,
            s->stats.mean_milli,s->stats.crc32,s->exposure_lines,s->gain16,
            s->manual_flags,s->ae_average,s->vertical_total,s->flat);
    kprintf("AppleHV camera sample histogram: n=%u %u %u %u %u %u %u %u %u\n",
            s->index,s->stats.histogram[0],s->stats.histogram[1],
            s->stats.histogram[2],s->stats.histogram[3],s->stats.histogram[4],
            s->stats.histogram[5],s->stats.histogram[6],s->stats.histogram[7]);
    }
#ifdef AHV_CAMERA_THUMBNAIL
    if(s->warmup_complete && !thumbnail_done){
        if(ahv_camera_thumbnail(plan->frame,plan->frame_bytes,kprintf))return AHV_CAPTURE_ARGUMENT;
        thumbnail_done=1;
    }
#endif
#ifdef AHV_CAMERA_PREVIEW
    if (s->warmup_complete && ahv_preview_native_present(plan->frame,plan->frame_bytes))
        return AHV_CAPTURE_GUARD;
#endif
    return 0;
}
#endif
#endif
#ifndef AHV_CAMERA_APP_BACKEND
void ahv_camera_native_probe(volatile uint32_t *rsb_page, Print print,
                             MapIO map_io, MapDevice map_device)
{
    rsb = rsb_page; kprintf = print;
    counter_state.last=0;counter_state.rejected=counter_state.exhausted=0;
#ifdef AHV_CAMERA_THUMBNAIL
    thumbnail_done=0;
#endif
    uintptr_t mapped = map_io(0x01c20000u, 0x1000);
    camera_page = mapped && map_device(mapped, 0x01c20000u, 0x01c21000u, 3) == mapped + 0x1000 ?
                  (volatile uint32_t *)mapped : NULL;
    if (!camera_page || !rsb) {
        kprintf("AppleHV camera gate0: mapping unavailable ccu=%u rsb=%u\n",
                !!camera_page, !!rsb);
        return;
    }
    AhvCameraIO io = {NULL, camera_read, camera_write, camera_pmic_read,
                     camera_pmic_write, camera_counter, camera_delay};
    AhvCameraResult result;
#ifdef AHV_CAMERA_CAPTURE
    uintptr_t csi = map_io(0x01cb0000u,0x1000);
    csi_page = csi && map_device(csi,0x01cb0000u,0x01cb1000u,3) == csi+0x1000 ?
               (volatile uint32_t *)csi : NULL;
    uintptr_t buffer = map_io(0x59000000u,0x100000);
    scratch = buffer && map_device(buffer,0x59000000u,0x59100000u,3) == buffer+0x100000 ?
              (volatile uint8_t *)buffer : NULL;
    if (!csi_page || !scratch) {
        kprintf("AppleHV camera capture: mapping unavailable csi=%u scratch=%u\n",
                !!csi_page,!!scratch); return;
    }
    for (uint32_t n = 0; n < 0x100000; ++n) scratch[n] = 0xa5;
    __asm__ volatile("dsb sy" ::: "memory");
    capture_result = (AhvCaptureResult){.error=AHV_CAPTURE_ARGUMENT};
#ifdef AHV_CAMERA_PREVIEW
    AhvPreviewBindings preview_bindings={map_io,map_device,print,camera_counter};
    ahv_preview_native_configure(&preview_bindings);
#endif
    int rc = ahv_camera_powered_run(&io,&result,1,capture_operation,NULL);
#ifdef AHV_CAMERA_PREVIEW
    if (ahv_preview_native_end() && !rc) rc=AHV_CAPTURE_RESTORE;
#endif
    kprintf("AppleHV camera counter: rejected=%u exhausted=%u workaround=a64-rollover\n",
            counter_state.rejected,counter_state.exhausted);
    AhvCaptureResult *r = &capture_result; AhvFrameStats *s = &r->stats;
    kprintf("AppleHV camera capture: address=%02x id=%02x%02x error=%d "
            "capture_error=%d stage=%u fd=%u status=%08x waited_ticks=%u "
            "sensor_writes=%u failed_reg=%04x csi_hz=%u "
            "vs=%u fd_events=%u startup_fd=%u\n",
            result.address,result.id_high,result.id_low,rc,r->error,r->stage,
            r->done,r->status,r->waited_ticks,r->sensor_writes,
            r->failed_sensor_register,r->csi_clock_hz,r->sync_events,
            r->frame_done_events,r->startup_done_events);
    kprintf("AppleHV camera frame: width=%u height=%u stride=%u format=%s "
            "crc32=%08x samples=%u min=%u max=%u mean_milli=%u "
            "unchanged_rows=%u accepted=%u\n",s->width,s->height,s->stride,
            ahv_capture_format ? "UYVY" : "YUYV",s->crc32,s->samples,
            s->luma_min,s->luma_max,s->mean_milli,s->unchanged_rows,
            !rc && r->done && r->guard_ok && r->restored && result.restored);
    kprintf("AppleHV camera histogram: %u %u %u %u %u %u %u %u\n",
            s->histogram[0],s->histogram[1],s->histogram[2],s->histogram[3],
            s->histogram[4],s->histogram[5],s->histogram[6],s->histogram[7]);
    kprintf("AppleHV camera DMA: device_sync=%u cpu_sync=%u line=64 "
            "en=%08x cap=%08x if=%08x cfg=%08x fifo0=%08x "
            "hsize=%08x vsize=%08x stride=%08x irq=%08x\n",
            r->dma_device_synced,r->dma_cpu_synced,armed_csi[0],armed_csi[1],
            armed_csi[2],armed_csi[3],armed_csi[4],armed_csi[5],armed_csi[6],
            armed_csi[7],armed_csi[8]);
    kprintf("AppleHV camera receiver: before_stop=%08x fifo=%08x pclk=%08x "
            "status=%08x\n",stopped_csi[0],stopped_csi[1],stopped_csi[2],stopped_csi[3]);
    kprintf("AppleHV camera stream: samples=%u ticks=%u sensor_standby=%u\n",
            r->stream_samples,r->stream_ticks,r->sensor_standby);
    kprintf("AppleHV camera restore: csi=%u idle=%u standby=%u guards=%u "
            "power=%u csi_error=%d power_error=%d pmic_before="
            "%02x/%02x/%02x/%02x/%02x pmic_after=%02x/%02x/%02x/%02x/%02x\n",
            r->restored,r->csi_idle,r->sensor_standby,r->guard_ok,result.restored,
            r->restore_error,result.restore_error,
            result.pmic_before[0],result.pmic_before[1],result.pmic_before[2],
            result.pmic_before[3],result.pmic_before[4],result.pmic_after[0],
            result.pmic_after[1],result.pmic_after[2],result.pmic_after[3],
            result.pmic_after[4]);
#else
    int rc = ahv_camera_gate0(&io, &result);
    kprintf("AppleHV camera gate0: bus=gpio-PE12-PE13 address=%02x "
            "id=%02x%02x error=%d stage=%u restored=%u restore_error=%d "
            "mclk_hz=24000000 capture=0 sensor_value_writes=0\n",
            result.address, result.id_high, result.id_low, rc, result.stage,
            result.restored, result.restore_error);
    kprintf("AppleHV camera gate0: pmic_before=%02x/%02x/%02x/%02x/%02x "
            "pmic_after=%02x/%02x/%02x/%02x/%02x\n",
            result.pmic_before[0], result.pmic_before[1], result.pmic_before[2],
            result.pmic_before[3], result.pmic_before[4], result.pmic_after[0],
            result.pmic_after[1], result.pmic_after[2], result.pmic_after[3],
            result.pmic_after[4]);
#endif
}

#endif

#ifdef AHV_CAMERA_APP_BACKEND
static MapIO backend_map_io;
static MapDevice backend_map_device;
static AhvCameraPower backend_power;
static AhvCameraSession backend_session;
static int backend_mapped;

void ahv_camera_backend_configure(volatile uint32_t *rsb_page, AhvCameraPrint print,
                                  AhvCameraMapIO map_io, AhvCameraMapDevice map_device)
{
    if (backend_power.active || backend_mapped) return;
    rsb=rsb_page;kprintf=print;backend_map_io=map_io;backend_map_device=map_device;
}
uint64_t ahv_camera_backend_ticks(void) { return camera_counter(NULL); }
const AhvCameraSession *ahv_camera_backend_state(void) { return &backend_session; }
static int backend_control_register(uint16_t reg)
{ return reg == 0x3503 || reg == 0x3406 || reg == 0x3a00; }
int ahv_camera_backend_sensor_read(uint16_t reg, uint8_t *value)
{
    if (!backend_power.active || !backend_session.active || !powered_io ||
        !value || !backend_control_register(reg)) return AHV_CAPTURE_ARGUMENT;
    return ahv_camera_read_register(powered_io, reg, value);
}
int ahv_camera_backend_sensor_write(uint16_t reg, uint8_t value)
{
    if (!backend_power.active || !backend_session.active || !powered_io ||
        !backend_control_register(reg)) return AHV_CAPTURE_ARGUMENT;
    return ahv_camera_write_register(powered_io, reg, value);
}
static uintptr_t backend_map(uintptr_t physical, uint32_t bytes)
{
    uintptr_t v=backend_map_io(physical,bytes);
    return v && backend_map_device(v,physical,physical+bytes,3)==v+bytes ? v : 0;
}
static int backend_sync(void *context, uint32_t index, int cpu)
{
    (void)context;uint32_t midr,ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 0" : "=r"(midr));
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    uintptr_t first=(uintptr_t)scratch+index*0xa0000u;
    uint32_t bytes=ahv_capture_width*ahv_capture_height*2u+8192u;
    if (index>=AHV_CAMERA_RING_BUFFERS || !scratch || (first&63u) ||
        first>UINTPTR_MAX-bytes || ((midr>>4)&0xfff)!=0xd03 || ((ctr>>16)&15)!=4)
        return -1;
    /* The caller must establish a single mapping before any access. The
     * same ownership protocol supports Device or verified cacheable RAM.
     * Maintain only this allocation, because DMA can simultaneously own
     * other buffers in the reservation. Never clean stale data after DMA. */
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t line=first;line<first+bytes;line+=64) {
        if (cpu) __asm__ volatile("mcr p15, 0, %0, c7, c6, 1" :: "r"(line) : "memory");
        else __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
    return 0;
}
int ahv_camera_backend_end(void)
{
    int rc=ahv_camera_session_end(&backend_session);
    int power_rc=ahv_camera_power_cleanup(&backend_power);
    if (power_rc) rc=power_rc;
    const AhvCaptureResult *r=&backend_session.result;
    kprintf("AppleHV camera app restore: csi=%u idle=%u standby=%u guards=%u "
            "power=%u error=%d csi_error=%d power_error=%d pmic_mask=%x mmio_mask=%x "
            "begin_error=%d power_active=%u "
            "frames=%u dropped=%u ticks=%u\n",
            r->restored,r->csi_idle,r->sensor_standby,r->guard_ok,
            backend_power.result.restored,rc,r->restore_error,
            backend_power.result.restore_error,backend_power.result.restore_pmic_mask,
            backend_power.result.restore_mmio_mask,backend_power.result.error,
            backend_power.active,r->stream_samples,
            backend_session.dropped,r->stream_ticks);
    return rc;
}
int ahv_camera_backend_begin(void)
{
    if (backend_power.active || backend_session.active || !rsb || !kprintf ||
        !backend_map_io || !backend_map_device || ahv_capture_width!=640 ||
        ahv_capture_height!=480 || ahv_capture_format!=AHV_UYVY)
        return AHV_CAPTURE_ARGUMENT;
    if (!backend_mapped) {
        /* Never retry partial maps, which could create an alias. */
        backend_mapped=1;
        camera_page=(volatile uint32_t *)backend_map(0x01c20000,0x1000);
        csi_page=(volatile uint32_t *)backend_map(0x01cb0000,0x1000);
        scratch=(volatile uint8_t *)backend_map(0x59000000,0x300000);
    }
    if (!camera_page || !csi_page || !scratch) return AHV_CAPTURE_ARGUMENT;
    backend_session=(AhvCameraSession){0};
    for (uint32_t i=0;i<AHV_CAMERA_RING_BUFFERS;++i) {
        volatile uint32_t *p=(volatile uint32_t *)(scratch+i*0xa0000u);
        for (uint32_t n=0;n<(640u*480u*2u+8192u)/4u;++n) p[n]=0xa5a5a5a5;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    AhvCameraIO power_io={NULL,camera_read,camera_write,camera_pmic_read,
        camera_pmic_write,camera_counter,camera_delay};
    int rc=ahv_camera_power_begin(&backend_power,&power_io,
#ifdef AHV_CAMERA_ADOPT_ANALOG_RAIL
                                 AHV_CAMERA_ADOPT_ANALOG);
#else
                                 AHV_CAMERA_REQUIRE_OFF);
#endif
    if (rc) {
        const AhvCameraResult *r=&backend_power.result;
        kprintf("AppleHV camera app: power failed error=%d stage=%u restored=%u "
                "read_mask=%x rejection=%u pmic_before=%02x/%02x/%02x/%02x/%02x\n",
                rc,r->stage,r->restored,r->pmic_read_mask,r->power_rejection,
                r->pmic_before[0],r->pmic_before[1],r->pmic_before[2],
                r->pmic_before[3],r->pmic_before[4]);
        return rc;
    }
    powered_io=&backend_power.io;
    AhvCaptureIO io={NULL,camera_read,camera_write,csi_read,csi_write,
        sensor_read,sensor_write,camera_counter,camera_delay,NULL};
    AhvCameraSessionPlan plan={.sensor={640,480,AHV_UYVY,0x59001000,
        640*480*2,scratch+4096,ahv_capture_settings,ahv_capture_setting_count},
        .buffer_sync=backend_sync};
    for (uint32_t i=0;i<AHV_CAMERA_RING_BUFFERS;++i)
        plan.buffers[i]=(AhvCameraBuffer){scratch+4096+i*0xa0000u,0x59001000+i*0xa0000u};
    rc=ahv_camera_session_begin(&backend_session,&io,&plan);
    kprintf("AppleHV camera app: begin error=%d stage=%u flip=%02x mirror=%02x "
            "orientation=%u buffers=4 dma=59001000 single_core=1\n",rc,
            backend_session.result.stage,backend_session.result.sensor_flip_register,
            backend_session.result.sensor_mirror_register,backend_session.result.orientation_verified);
    if (rc) { int restore=ahv_camera_backend_end();if (restore) return restore; }
    return rc;
}
int ahv_camera_backend_poll(AhvCapturedFrame *frame)
{
    int rc=ahv_camera_session_poll(&backend_session);
    if (rc) return rc;
    rc=ahv_camera_session_acquire(&backend_session,frame);
    if (!rc && frame->completed_ticks-backend_session.started_ticks<16800000u) {
        rc=ahv_camera_session_release(&backend_session,frame->index);
        return rc ? rc : AHV_CAMERA_FRAME_NONE;
    }
    return rc;
}
int ahv_camera_backend_release(uint32_t index)
{ return ahv_camera_session_release(&backend_session,index); }
int ahv_camera_backend_sample(const AhvCapturedFrame *frame, AhvStreamSample *sample)
{ return ahv_camera_session_sample(&backend_session,frame,sample); }
#endif
