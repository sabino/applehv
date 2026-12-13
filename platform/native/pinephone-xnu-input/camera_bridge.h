/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_BRIDGE_H
#define AHV_CAMERA_BRIDGE_H
#include "camera_preview.h"
#include "camera_still.h"
#include <stdint.h>

#define AHV_CAMERA_BRIDGE_ARGUMENT ((int32_t)0xe00002c2u)
#define AHV_CAMERA_BRIDGE_UNSUPPORTED ((int32_t)0xe00002c7u)
#define AHV_CAMERA_BRIDGE_BUSY ((int32_t)0xe00002d5u)
#define AHV_CAMERA_BRIDGE_ABORTED ((int32_t)0xe00002ebu)
#define AHV_CAMERA_BRIDGE_IO_ERROR ((int32_t)0xe00002cau)
enum { AHV_CAMERA_QUEUE_CAPACITY = 6, AHV_CAMERA_REQUEST_BYTES = 60 };
typedef enum {
    AHV_CAMERA_STREAM_LEGACY = 0,
    AHV_CAMERA_STREAM_H1ISP = 1
} AhvCameraStream;

/* The legacy capture message contains three 64-bit user-space cookies.
 * They are notification data, never kernel function pointers. */
typedef struct {
    uint32_t callback, callback_hi, refcon, refcon_hi, argument, argument_hi;
    uint32_t surface_id, sensor_width, sensor_height;
    uint32_t crop_x, crop_y, crop_width, crop_height, flags, mode;
} AhvCameraRequest;
typedef struct {
    union {
        AhvBgraSurface bgra;
        AhvYuyvSurface yuyv;
    };
    uint32_t format, port, ownership;
    uintptr_t surface, descriptor, mapping;
} AhvCameraDestination;
typedef struct {
    void *context;
    /* Acquire returns a retained, mapped destination and retained client.
     * Failure must release any partial acquisition internally. */
    int32_t (*acquire)(void *, uintptr_t client, uint32_t surface_id,
                       AhvCameraDestination *);
    void (*release)(void *, uintptr_t client, AhvCameraDestination *);
    /* End surface ownership before every notification, including cancellation.
     * produced is true only when pixel conversion finished successfully. */
    int32_t (*finish)(void *, AhvCameraDestination *, int produced);
    int32_t (*complete)(void *, uintptr_t client, const AhvCameraRequest *,
                        uint32_t port, int32_t result);
} AhvCameraBridgeIO;
typedef struct {
    uintptr_t client;
    AhvCameraRequest request;
    AhvCameraDestination destination;
} AhvCameraPending;
typedef struct {
    AhvCameraBridgeIO io;
    AhvCameraStream stream;
    AhvCameraPending pending[AHV_CAMERA_QUEUE_CAPACITY];
    uint32_t count, submitted, delivered, failed, cancelled, notify_failed;
} AhvCameraBridge;

/* Synchronous thumbnail transfer. Callback words and compositor flags must
 * be zero. H1ISP ignores the unused LayerID word when flags are zero, as the
 * stock wrapper leaves it uninitialized. No arbitrary surface blits. */
typedef struct {
    uint32_t callback, callback_hi, refcon, refcon_hi, argument, argument_hi;
    uint32_t source_id, destination_id, framebuffer, swap, layer, flags;
} AhvCameraTransferRequest;

/* The caller serializes all entry points with one kernel command gate.
 * Initialization is only valid for a new/drained bridge. */
int ahv_camera_bridge_init(AhvCameraBridge *, const AhvCameraBridgeIO *);
/* The caller selects this contract only after checking the original build.
 * H1ISP uses landscape preview, YUYV or BGRA, and a 512x384
 * thumbnail. The stock 1600x1200 still is resampled from the shared VGA
 * capture; it does not claim a higher-resolution sensor acquisition. VGA
 * requests remain supported for the explicitly diagnostic adapter. */
int ahv_camera_bridge_init_stream(AhvCameraBridge *, const AhvCameraBridgeIO *,
                                  AhvCameraStream);
int32_t ahv_camera_bridge_submit(AhvCameraBridge *, uintptr_t client,
                                 const void *request, size_t request_bytes);
/* Consumes one destination only after an actual, CPU-owned capture exists.
 * No frame is synthesized. A failed conversion completes with an error. */
int32_t ahv_camera_bridge_deliver(AhvCameraBridge *,
                                  const volatile uint8_t *uyvy, size_t bytes,
                                  uint32_t width, uint32_t height,
                                  uint32_t stride, unsigned quarter_turns);
int32_t ahv_camera_bridge_transfer(AhvCameraBridge *, uintptr_t client,
                                    const void *request, size_t request_bytes);
/* A zero client cancels all pending work. The caller prevents new submissions
 * from a closing client before calling this routine. */
void ahv_camera_bridge_cancel(AhvCameraBridge *, uintptr_t client,
                              int32_t result);
#endif
