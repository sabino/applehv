/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_STILL_H
#define AHV_CAMERA_STILL_H
#include "camera_preview.h"

typedef struct {
    volatile uint8_t *pixels;
    size_t bytes;
    uint32_t width, height, stride;
} AhvYuyvSurface;
/* Repack a real capture without inventing additional pixels. Rotation is
 * zero or two clockwise quarter turns; it preserves packed chroma pairs.
 * All bounds/non-overlap are checked before either converter writes output. */
int ahv_uyvy_to_yuyv(const volatile uint8_t *, size_t, uint32_t width,
                      uint32_t height, uint32_t stride, const AhvYuyvSurface *,
                      unsigned quarter_turns);
/* Nearest-neighbour scaling with independent luma and pair-averaged chroma.
 * Enlargement is limited to VGA capture -> stock 1600x1200 YUYV still.
 * Zero/two quarter turns preserve packed 4:2:2; odd widths are rejected. */
int ahv_uyvy_to_yuyv_scaled(const volatile uint8_t *, size_t, uint32_t width,
                             uint32_t height, uint32_t stride,
                             const AhvYuyvSurface *, unsigned quarter_turns);
/* Stock H1ISP yuvs uses video-range BT.601; the OV5640 capture is full-range. */
int ahv_uyvy_to_yuyv_video_scaled(const volatile uint8_t *, size_t, uint32_t width,
                                   uint32_t height, uint32_t stride,
                                   const AhvYuyvSurface *, unsigned quarter_turns);
int ahv_uyvy_to_bgra_scaled(const volatile uint8_t *, size_t, uint32_t width,
                             uint32_t height, uint32_t stride,
                             const AhvBgraSurface *, unsigned quarter_turns);
/* Full-range BT.601 YUYV to opaque BGRA, with nearest-neighbour reduction.
 * YUYV source may include the stock still; destination is at most VGA. */
int ahv_yuyv_to_bgra_scaled(const AhvYuyvSurface *, const AhvBgraSurface *);
int ahv_yuyv_video_to_bgra_scaled(const AhvYuyvSurface *, const AhvBgraSurface *);
int ahv_bgra_to_bgra_scaled(const AhvBgraSurface *, const AhvBgraSurface *);
#endif
