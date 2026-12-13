/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_BITMAP_QUEUE_H
#define AHV_CAMERA_BITMAP_QUEUE_H
#include <stddef.h>
#include <stdint.h>

enum { AHV_CAMERA_BITMAP_SLOTS = 6 };
typedef struct {
    const void *base;
    uint32_t width, height, stride;
    size_t bytes;
} AhvCameraBitmapPixels;
typedef void (*AhvCameraBitmapRelease)(uint32_t, uint32_t, uint32_t, void *);
typedef struct {
    void *context;
    unsigned (*collect)(void *, uintptr_t queue);
    /* Acquire retains and locks an opaque BGRA surface. Failure cleans up
     * partial acquisition; success keeps pixels valid until release_pixels. */
    int (*acquire)(void *, uintptr_t surface, AhvCameraBitmapPixels *);
    void (*release_pixels)(void *, uintptr_t surface);
    uint32_t (*register_buffer)(void *, uintptr_t queue,
                                const AhvCameraBitmapPixels *);
    void (*delete_buffer)(void *, uintptr_t queue, uint32_t buffer);
    /* Success owns one release callback. Failure owns none. A synchronous
     * release is allowed; the callback's second argument is the buffer ID. */
    int (*insert)(void *, uintptr_t queue, uint32_t buffer,
                  AhvCameraBitmapRelease, void *cookie);
    void (*recycle)(void *, uintptr_t device, uintptr_t surface);
} AhvCameraBitmapIO;
typedef struct {
    uint32_t state, buffer;
    uintptr_t queue, device, surface;
    const AhvCameraBitmapIO *io;
} AhvCameraBitmapSlot;
typedef struct {
    AhvCameraBitmapSlot slots[AHV_CAMERA_BITMAP_SLOTS];
    /* Zero permits all slots. A lower limit leaves producer buffers available
     * while the renderer retains images. Configure before first submission. */
    uint32_t max_in_flight, budget_drops;
} AhvCameraBitmapQueue;

/* Start with a zeroed pool. Bindings outlive every submitted frame. Queue
 * destruction must invoke its pending callbacks before releasing the device.
 * The binding serializes queue operations; recycling may reenter submission.
 * Returns 0 if accepted, 1 if dropped/recycled, -1 for invalid bindings.
 * No image copy: source ownership lasts until the display queue releases it. */
int ahv_camera_bitmap_submit(AhvCameraBitmapQueue *, const AhvCameraBitmapIO *,
                             uintptr_t queue, uintptr_t device,
                             uintptr_t surface);
#endif
