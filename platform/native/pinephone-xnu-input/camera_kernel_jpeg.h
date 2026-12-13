/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_KERNEL_JPEG_H
#define AHV_CAMERA_KERNEL_JPEG_H
#include "camera_still.h"
enum {
    AHV_JPEG_ARGUMENT = -1,
    AHV_JPEG_CAPACITY = -2,
    AHV_JPEG_YUVS = 0x79757673,
    AHV_JPEG_YUVF = 0x79757666
};
/* Original, freestanding baseline JPEG encoder. No allocation or floating
 * point. Input is packed YUYV, video-range yuvs or full-range yuvf. The caller
 * owns and pins both disjoint mappings for this synchronous operation.
 * Failure always reports zero bytes; partial output must not be published.
 * Geometry is capped at the stock 7E18 1600x1200 still contract. */
int ahv_camera_kernel_jpeg_encode(const AhvYuyvSurface *, uint32_t format,
                                 volatile uint8_t *, size_t capacity,
                                 size_t *written);
#endif
