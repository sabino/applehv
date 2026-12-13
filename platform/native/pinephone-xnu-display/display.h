/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_XNU_DISPLAY_H
#define APPLEHV_PINEPHONE_XNU_DISPLAY_H

#include <stdint.h>

typedef enum {
    AHV_DISPLAY_PIXEL_XRGB8888 = 1
} AhvDisplayPixelFormat;

typedef struct {
    void *pixels;
    uint32_t width;
    uint32_t height;
    uint32_t stride_bytes;
    uint64_t buffer_length;
    AhvDisplayPixelFormat format;
} AhvDisplaySurface;

typedef enum {
    AHV_DISPLAY_OK = 0,
    AHV_DISPLAY_INVALID = -1,
    AHV_DISPLAY_UNSUPPORTED = -2,
    AHV_DISPLAY_DIMENSION_MISMATCH = -3,
    AHV_DISPLAY_OVERFLOW = -4,
    AHV_DISPLAY_BUFFER_TOO_SMALL = -5,
    AHV_DISPLAY_OVERLAP = -6
} AhvDisplayResult;

/*
 * Copy visible XRGB8888 pixels row by row between caller-mapped surfaces.
 * Destination row padding is preserved. The complete source and destination
 * layouts and ranges are validated before the first write. Exact same-storage
 * presents (same pointer, dimensions, format, and stride) are successful
 * no-ops; all other overlapping pixel spans are rejected.
 *
 * The caller owns mapping validity, synchronization, cache maintenance, and
 * any display commit/VSync operation. This routine allocates nothing, uses no
 * libc, and makes no claim that a panel or scanout engine is active.
 */
AhvDisplayResult ahv_display_present(const AhvDisplaySurface *source,
                                     const AhvDisplaySurface *destination);

/* Copy one XRGB8888 source row to two destination rows at 2x scale. */
AhvDisplayResult ahv_display_present_row_2x(
    const AhvDisplaySurface *source_row,
    const AhvDisplaySurface *destination,
    uint32_t destination_x, uint32_t destination_y);

/* Fill only the visible pixels; preserve row padding and the reserved tail. */
AhvDisplayResult ahv_display_fill(const AhvDisplaySurface *destination,
                                  uint32_t color);

/* Copy bytes from a caller-validated, volatile framebuffer mapping. Aligned
 * XRGB rows use four-word bursts on ARM; unusual offsets and lengths keep
 * byte access.
 * The caller owns bounds, non-overlap, and any cache synchronization. */
static inline __attribute__((always_inline)) void
ahv_display_copy_mapped(const volatile void *source, void *destination,
                        uint32_t length)
{
    const volatile uint8_t *input = (const volatile uint8_t *)source;
    uint8_t *output = (uint8_t *)destination;
    if ((((uintptr_t)input | (uintptr_t)output | length) & 3u) == 0u) {
        const volatile uint32_t *pixels =
            (const volatile uint32_t *)input;
        uint32_t *words = (uint32_t *)output;
        uint32_t index = 0;
#if defined(__arm__) && defined(__thumb__)
        for (; index + 4u <= length / 4u; index += 4u) {
            const volatile uint32_t *from = pixels + index;
            uint32_t *to = words + index;
            __asm__ volatile(
                "ldmia %[from]!, {r2,r3,r4,r5}\n\t"
                "stmia %[to]!, {r2,r3,r4,r5}"
                : [from] "+r" (from), [to] "+r" (to)
                : : "r2", "r3", "r4", "r5", "memory");
        }
#endif
        for (; index < length / 4u; ++index) {
            words[index] = pixels[index];
        }
    } else {
        for (uint32_t index = 0; index < length; ++index) {
            output[index] = input[index];
        }
    }
}

#endif
