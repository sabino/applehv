/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_KERNEL_JPEG_BRIDGE_H
#define AHV_CAMERA_KERNEL_JPEG_BRIDGE_H
#include "camera_kernel_jpeg.h"
#include "camera_bridge.h"

typedef struct {
    AhvYuyvSurface data;
    uint32_t format, ownership;
    uintptr_t surface, descriptor, mapping;
} AhvKernelJpegSurface;
typedef struct {
    void *context;
    /* Failure releases partial acquisition inside the adapter. */
    int32_t (*acquire)(void *, uint32_t id, int writing, AhvKernelJpegSurface *);
    int32_t (*finish)(void *, AhvKernelJpegSurface *, int produced);
    void (*release)(void *, AhvKernelJpegSurface *);
} AhvKernelJpegIO;

/* Exact stock selector 3 structure: ten 32-bit words. Word 6 is an output
 * byte count, never an input pointer. Words 0/3 must be zero for IOSurfaces;
 * words 1/4 are IDs, 2/5 allocation sizes, and 7/8 the input dimensions.
 * Caller serializes the entire synchronous operation with one command gate. */
int32_t ahv_camera_kernel_jpeg_request(const AhvKernelJpegIO *,
    const void *input, size_t input_bytes, void *output, size_t output_bytes);
#endif
