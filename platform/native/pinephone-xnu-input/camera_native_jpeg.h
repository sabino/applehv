/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_NATIVE_JPEG_H
#define AHV_CAMERA_NATIVE_JPEG_H
#include <stdint.h>
#include <stddef.h>
typedef struct {
    int32_t (*encode)(void *sample_buffer, void **surface, uint32_t *length);
    int32_t (*lock)(void *, uint32_t, void *);
    int32_t (*unlock)(void *, uint32_t, void *);
    uint32_t (*bytes)(void *), (*format)(void *);
    const uint8_t *(*address)(void *);
    void (*release)(void *);
} AhvCameraNativeJPEGAPI;
/* Four-argument native Celestial JPEG ABI. The scratch pixel buffer is unused:
 * the H1ISP integration supplies genuine VGA BGRA to the stock software encoder.
 * Success transfers one compressed IOSurface reference plus its JPEG length.
 * Unverified, empty or truncated output is released and reported as failure. */
int32_t ahv_camera_native_jpeg(const AhvCameraNativeJPEGAPI *, void *sample_buffer,
                               void *scratch, void **surface, uint32_t *length);
#endif
