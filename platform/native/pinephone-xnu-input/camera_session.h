/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_SESSION_H
#define AHV_CAMERA_SESSION_H
#include "camera_capture.h"

#define AHV_CAMERA_RING_BUFFERS 4u
enum { AHV_CAMERA_FRAME_NONE = 1 };
typedef enum {
    AHV_CAMERA_BUFFER_FREE, AHV_CAMERA_BUFFER_PENDING,
    AHV_CAMERA_BUFFER_CURRENT, AHV_CAMERA_BUFFER_READY, AHV_CAMERA_BUFFER_CPU
} AhvCameraBufferOwner;
typedef struct {
    volatile uint8_t *frame;
    uint32_t dma_physical;
} AhvCameraBuffer;
typedef struct {
    AhvCapturePlan sensor;
    AhvCameraBuffer buffers[AHV_CAMERA_RING_BUFFERS];
    /* Sync exactly this guarded allocation, never a neighbouring live DMA
     * buffer. cpu=0 transfers to device; cpu=1 transfers to CPU. */
    int (*buffer_sync)(void *, uint32_t index, int cpu);
} AhvCameraSessionPlan;
typedef struct {
    const volatile uint8_t *pixels;
    uint32_t bytes, width, height, stride, index, sequence;
    uint64_t completed_ticks;
} AhvCapturedFrame;
typedef struct {
    AhvCaptureIO io;
    AhvCameraSessionPlan plan;
    AhvCaptureResult result;
    uint32_t saved_ccu[6], saved_csi[12];
    AhvCameraBufferOwner owner[AHV_CAMERA_RING_BUFFERS];
    uint32_t sequence[AHV_CAMERA_RING_BUFFERS];
    uint64_t completed_ticks[AHV_CAMERA_RING_BUFFERS];
    uint64_t started_ticks, last_progress_ticks, last_sync_ticks;
    int current, pending;
    uint32_t active, clocks_touched, receiver_touched, sensor_touched;
    uint32_t current_done, next_sequence, dropped;
} AhvCameraSession;

/* Zero-initialize once; serialize all calls. Sensor must already be powered
 * and exclusively owned. Every frame has 4 KiB poison guards on both sides,
 * in the reserved 0x59000000..0x59300000 physical region. begin configures the
 * sensor and receiver; poll is bounded to one status observation. Hardware
 * keeps capturing while CPU converts a different completed buffer.
 * A pending address becomes current only at a later observed VSYNC; the old
 * current is returned only after that handoff and an observed frame-done.
 * Starvation reuses the current DMA buffer and never steals CPU ownership. */
int ahv_camera_session_begin(AhvCameraSession *, const AhvCaptureIO *,
                              const AhvCameraSessionPlan *);
int ahv_camera_session_poll(AhvCameraSession *);
/* Take the latest complete frame; discard older READY frames. Does not expose
 * CURRENT/PENDING buffers. NONE is not a failure. Retain until release/end. */
int ahv_camera_session_acquire(AhvCameraSession *, AhvCapturedFrame *);
int ahv_camera_session_release(AhvCameraSession *, uint32_t index);
int ahv_camera_session_sample(AhvCameraSession *, const AhvCapturedFrame *,
                               AhvStreamSample *);
/* Idempotent stop, standby, restoration and guard verification. Invalidates
 * all acquired views; caller must finish pixel access before invoking it.
 * Runtime hardware errors also end the session; power restoration remains
 * the caller's responsibility. */
int ahv_camera_session_end(AhvCameraSession *);
#endif
