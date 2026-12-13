/* SPDX-License-Identifier: MIT */
#ifndef AHV_CAMERA_PREVIEW_H
#define AHV_CAMERA_PREVIEW_H
#include <stddef.h>
#include <stdint.h>
typedef struct {
    volatile uint8_t *pixels;
    size_t bytes;
    uint32_t width, height, stride;
} AhvBgraSurface;
/* Full-range BT.601 packed UYVY -> B,G,R,255. Validates every extent and
 * source/destination non-overlap before writing any destination byte. */
int ahv_uyvy_to_bgra(const volatile uint8_t *, size_t, uint32_t width,
                      uint32_t height, uint32_t stride, const AhvBgraSurface *);
/* Rotate clockwise by one or three quarter turns and nearest-neighbour
 * reduce while converting only destination pixels. Out dimensions may not
 * exceed the rotated source; all extents/non-overlap validated first. */
int ahv_uyvy_to_bgra_rotated(const volatile uint8_t *, size_t, uint32_t width,
                              uint32_t height, uint32_t stride,
                              const AhvBgraSurface *, unsigned quarter_turns);
int ahv_bgra_blit(const AhvBgraSurface *, uint32_t x, uint32_t y,
                    const AhvBgraSurface *);
/* Nearest-neighbour 2:1 reduction into an existing surface rectangle. */
int ahv_bgra_blit_half(const AhvBgraSurface *destination, uint32_t x, uint32_t y,
                        const AhvBgraSurface *source);
int ahv_bgra_region_save(const AhvBgraSurface *, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height,
                           volatile uint8_t *backup, size_t bytes);
int ahv_bgra_region_restore(const AhvBgraSurface *, uint32_t x, uint32_t y,
                              uint32_t width, uint32_t height,
                              const volatile uint8_t *backup, size_t bytes);
uint32_t ahv_preview_crc32(const volatile uint8_t *, size_t);
#endif
