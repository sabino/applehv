/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_CAPTURE_H
#define AHV_CAMERA_CAPTURE_H
#include "camera_gate0.h"
#include <stddef.h>
enum { AHV_YUYV = 0, AHV_UYVY = 1, AHV_CAPTURE_ARGUMENT = -20,
       AHV_CAPTURE_BUSY = -21, AHV_CAPTURE_CLOCK = -22,
       AHV_CAPTURE_SENSOR = -23, AHV_CAPTURE_TIMEOUT = -24,
       AHV_CAPTURE_OVERFLOW = -25, AHV_CAPTURE_GUARD = -26,
       AHV_CAPTURE_FLAT = -27, AHV_CAPTURE_RESTORE = -28,
       AHV_CAPTURE_DMA_SYNC = -29 };
typedef struct {
    uint16_t reg;
    uint8_t value, mask;
    uint16_t delay_ms;
} AhvSensorSetting;
typedef struct {
    uint32_t width, height, stride, format, samples, crc32;
    uint32_t luma_min, luma_max, luma_sum, mean_milli, histogram[8];
    uint32_t unchanged_rows;
} AhvFrameStats;
int ahv_frame_stats(const volatile uint8_t *, size_t, uint32_t width,
                    uint32_t height, uint32_t stride, uint32_t format,
                    AhvFrameStats *);
typedef struct {
    void *context;
    uint32_t (*ccu_read)(void *, uint32_t);
    void (*ccu_write)(void *, uint32_t, uint32_t);
    uint32_t (*csi_read)(void *, uint32_t);
    void (*csi_write)(void *, uint32_t, uint32_t);
    int (*sensor_read)(void *, uint16_t, uint8_t *);
    int (*sensor_write)(void *, uint16_t, uint8_t);
    uint64_t (*counter)(void *);
    int (*delay)(void *, uint32_t);
    /* Noncoherent DMA ownership: 0 = device, 1 = CPU; return 0 on success. */
    int (*dma_sync)(void *, int);
} AhvCaptureIO;
typedef struct {
    uint32_t width, height, format, dma_physical, frame_bytes;
    volatile uint8_t *frame;
    const AhvSensorSetting *settings;
    uint32_t setting_count;
} AhvCapturePlan;
typedef struct {
    int error, restore_error;
    uint32_t stage, done, restored, status, waited_ticks, sensor_writes;
    uint32_t csi_clock_hz, guard_ok, csi_idle, sensor_standby;
    uint32_t sync_events, frame_done_events, startup_done_events;
    uint32_t dma_device_synced, dma_cpu_synced;
    uint32_t stream_samples, stream_ticks;
    uint32_t sensor_flip_register, sensor_mirror_register, orientation_verified;
    uint16_t failed_sensor_register;
    AhvFrameStats stats;
} AhvCaptureResult;
/* Exclusive camera ownership, powered reset-address sensor. Caller must
 * provide 4 KiB poison guards directly before and after the frame. */
int ahv_camera_capture(const AhvCaptureIO *, const AhvCapturePlan *,
                       AhvCaptureResult *);
typedef struct {
    uint32_t index, elapsed_ticks, warmup_complete, exposure_lines, gain16;
    uint32_t manual_flags, ae_average, vertical_total;
    uint32_t diagnostics_valid;
    int flat;
    AhvFrameStats stats;
} AhvStreamSample;
typedef struct {
    uint32_t warmup_ms, sample_count, period_ms;
    void *context;
    /* Receiver is stopped/idle and CPU owns the complete frame here.
     * Sensor remains streaming; callback must return promptly. */
    int (*sample)(void *, const AhvCapturePlan *, const AhvStreamSample *);
    /* 0/1 = every frame; 2..32 = periodic full statistics/exposure reads.
     * First and final frames are always measured. Guards, row-poison checks
     * and DMA ownership remain mandatory for every accepted capture. */
    uint32_t diagnostics_period;
} AhvStreamPlan;
/* Consecutive accepted captures from one continuous sensor stream. Receiver
 * pauses during CPU statistics/callbacks; no claim of every sensor frame. */
int ahv_camera_stream(const AhvCaptureIO *, const AhvCapturePlan *,
                       const AhvStreamPlan *, AhvCaptureResult *);
#endif
