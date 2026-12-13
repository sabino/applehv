/* SPDX-License-Identifier: MIT
 * Original bounded RAM-to-RAM XRGB8888 frame copy core.
 */
#include "display.h"

typedef struct {
    uintptr_t start;
    uintptr_t end;
    uint64_t row_bytes;
    uint64_t span_bytes;
} ValidatedSurface;

static int checked_add_u64(uint64_t left, uint64_t right, uint64_t *result)
{
    if (left > UINT64_MAX - right) {
        return 0;
    }
    *result = left + right;
    return 1;
}

static AhvDisplayResult validate_surface(const AhvDisplaySurface *surface,
                                         ValidatedSurface *validated)
{
    uint64_t row_bytes;
    uint64_t preceding_rows;
    uint64_t span_bytes;
    uintptr_t start;

    if (surface == 0 || validated == 0 || surface->pixels == 0 ||
        surface->width == 0 || surface->height == 0) {
        return AHV_DISPLAY_INVALID;
    }
    if (surface->format != AHV_DISPLAY_PIXEL_XRGB8888) {
        return AHV_DISPLAY_UNSUPPORTED;
    }
    /* uint32_t width times four always fits in uint64_t. */
    row_bytes = (uint64_t)surface->width * 4u;
    if ((uint64_t)surface->stride_bytes < row_bytes) {
        return AHV_DISPLAY_INVALID;
    }
    /* Both factors are uint32_t, so their product fits in uint64_t. */
    preceding_rows = (uint64_t)(surface->height - 1u) *
                     (uint64_t)surface->stride_bytes;
    if (!checked_add_u64(preceding_rows, row_bytes, &span_bytes)) {
        return AHV_DISPLAY_OVERFLOW;
    }
    if (span_bytes > surface->buffer_length) {
        return AHV_DISPLAY_BUFFER_TOO_SMALL;
    }
    if (span_bytes > (uint64_t)UINTPTR_MAX) {
        return AHV_DISPLAY_OVERFLOW;
    }

    start = (uintptr_t)surface->pixels;
    if (start > UINTPTR_MAX - (uintptr_t)span_bytes) {
        return AHV_DISPLAY_OVERFLOW;
    }
    validated->start = start;
    validated->end = start + (uintptr_t)span_bytes;
    validated->row_bytes = row_bytes;
    validated->span_bytes = span_bytes;
    return AHV_DISPLAY_OK;
}

AhvDisplayResult ahv_display_present(const AhvDisplaySurface *source,
                                     const AhvDisplaySurface *destination)
{
    ValidatedSurface src;
    ValidatedSurface dst;
    AhvDisplayResult result;
    const volatile uint8_t *source_pixels;
    volatile uint8_t *destination_pixels;
    uint32_t height;
    uint32_t source_stride;
    uint32_t destination_stride;
    uint64_t row_bytes;

    result = validate_surface(source, &src);
    if (result != AHV_DISPLAY_OK) {
        return result;
    }
    result = validate_surface(destination, &dst);
    if (result != AHV_DISPLAY_OK) {
        return result;
    }
    if (source->width != destination->width ||
        source->height != destination->height) {
        return AHV_DISPLAY_DIMENSION_MISMATCH;
    }
    if (source->pixels == destination->pixels &&
        source->stride_bytes == destination->stride_bytes &&
        source->format == destination->format) {
        return AHV_DISPLAY_OK;
    }
    if (src.start < dst.end && dst.start < src.end) {
        return AHV_DISPLAY_OVERLAP;
    }

    /* Snapshot all descriptor values before writes can alias either struct. */
    source_pixels = (const volatile uint8_t *)source->pixels;
    destination_pixels = (volatile uint8_t *)destination->pixels;
    height = source->height;
    source_stride = source->stride_bytes;
    destination_stride = destination->stride_bytes;
    row_bytes = src.row_bytes;

    for (uint32_t row = 0; row < height; ++row) {
        uint64_t source_offset = (uint64_t)row * source_stride;
        uint64_t destination_offset =
            (uint64_t)row * destination_stride;
        const volatile uint8_t *src_row = source_pixels +
                                          (uintptr_t)source_offset;
        volatile uint8_t *dst_row = destination_pixels +
                                    (uintptr_t)destination_offset;
        for (uint64_t byte = 0; byte < row_bytes; ++byte) {
            dst_row[byte] = src_row[byte];
        }
    }
    return AHV_DISPLAY_OK;
}

AhvDisplayResult ahv_display_present_row_2x(
    const AhvDisplaySurface *source_row,
    const AhvDisplaySurface *destination,
    uint32_t destination_x, uint32_t destination_y)
{
    ValidatedSurface src;
    ValidatedSurface dst;
    AhvDisplayResult result = validate_surface(source_row, &src);
    if (result != AHV_DISPLAY_OK) {
        return result;
    }
    result = validate_surface(destination, &dst);
    if (result != AHV_DISPLAY_OK) {
        return result;
    }
    if (source_row->height != 1u ||
        (uint64_t)destination_x + (uint64_t)source_row->width * 2u >
            destination->width ||
        (uint64_t)destination_y + 2u > destination->height) {
        return AHV_DISPLAY_DIMENSION_MISMATCH;
    }
    if (src.start < dst.end && dst.start < src.end) {
        return AHV_DISPLAY_OVERLAP;
    }

    const volatile uint8_t *input =
        (const volatile uint8_t *)source_row->pixels;
    volatile uint8_t *output = (volatile uint8_t *)destination->pixels;
    const uint32_t destination_stride = destination->stride_bytes;
    const uint32_t output_x_bytes = destination_x * 4u;
    if ((((uintptr_t)input | (uintptr_t)output |
          (uintptr_t)destination_stride) & 3u) == 0u) {
        /* A packed pixel needs one load and four aligned stores. The panel
         * is Device-mapped, so byte stores cost separate bus transactions. */
        const volatile uint32_t *source_pixels =
            (const volatile uint32_t *)input;
        volatile uint32_t *first = (volatile uint32_t *)(output +
            (uintptr_t)destination_y * destination_stride + output_x_bytes);
        volatile uint32_t *second = (volatile uint32_t *)(output +
            (uintptr_t)(destination_y + 1u) * destination_stride +
            output_x_bytes);
        for (uint32_t x = 0; x < source_row->width; ++x) {
            uint32_t pixel = source_pixels[x];
            first[x * 2u] = pixel;
            first[x * 2u + 1u] = pixel;
            second[x * 2u] = pixel;
            second[x * 2u + 1u] = pixel;
        }
        return AHV_DISPLAY_OK;
    }
    /* Preserve byte-addressable surfaces with unaligned strides. */
    for (uint32_t x = 0; x < source_row->width; ++x) {
        uint32_t input_byte = x * 4u;
        uint32_t output_byte = output_x_bytes + x * 8u;
        for (uint32_t row = 0; row < 2u; ++row) {
            volatile uint8_t *pixel = output +
                (uintptr_t)(destination_y + row) * destination_stride +
                output_byte;
            for (uint32_t component = 0; component < 4u; ++component) {
                uint8_t value = input[input_byte + component];
                pixel[component] = value;
                pixel[component + 4u] = value;
            }
        }
    }
    return AHV_DISPLAY_OK;
}

AhvDisplayResult ahv_display_fill(const AhvDisplaySurface *destination,
                                  uint32_t color)
{
    ValidatedSurface validated;
    AhvDisplayResult result = validate_surface(destination, &validated);
    if (result != AHV_DISPLAY_OK) {
        return result;
    }
    volatile uint8_t *output = (volatile uint8_t *)destination->pixels;
    for (uint32_t y = 0; y < destination->height; ++y) {
        volatile uint8_t *row = output + (uintptr_t)y *
                                destination->stride_bytes;
        for (uint32_t x = 0; x < destination->width; ++x) {
            for (uint32_t component = 0; component < 4u; ++component) {
                row[x * 4u + component] =
                    (uint8_t)(color >> (component * 8u));
            }
        }
    }
    return AHV_DISPLAY_OK;
}
