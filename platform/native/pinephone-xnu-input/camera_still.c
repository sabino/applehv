/* SPDX-License-Identifier: MIT */
#include "camera_still.h"

static int valid_geometry(const volatile uint8_t *p, size_t bytes, uint32_t w,
                           uint32_t h, uint32_t stride, uint32_t pixel_bytes,
                           uint32_t max_width, uint32_t max_height)
{
    return p && w && h && w <= max_width && h <= max_height && stride >= w * pixel_bytes &&
           (uint64_t)(h - 1u) * stride + w * pixel_bytes <= bytes &&
           (uintptr_t)p <= UINTPTR_MAX - bytes;
}
static int valid(const volatile uint8_t *p, size_t bytes, uint32_t w,
                  uint32_t h, uint32_t stride, uint32_t pixel_bytes)
{
    return valid_geometry(p, bytes, w, h, stride, pixel_bytes, 640, 480);
}
static int separate(const volatile uint8_t *a, size_t na,
                    const volatile uint8_t *b, size_t nb)
{
    return (uintptr_t)a + na <= (uintptr_t)b || (uintptr_t)b + nb <= (uintptr_t)a;
}
int ahv_uyvy_to_yuyv(const volatile uint8_t *source, size_t bytes,
                      uint32_t width, uint32_t height, uint32_t stride,
                      const AhvYuyvSurface *out, unsigned turns)
{
    if (!out || (turns != 0 && turns != 2) || (width & 1u) ||
        !valid(source, bytes, width, height, stride, 2) ||
        !valid(out->pixels, out->bytes, out->width, out->height, out->stride, 2) ||
        out->width != width || out->height != height ||
        !separate(source, bytes, out->pixels, out->bytes)) return -1;
    for (uint32_t y = 0; y < height; ++y) {
        const volatile uint8_t *row = source + (size_t)(turns ? height - 1u - y : y) * stride;
        volatile uint8_t *d = out->pixels + (size_t)y * out->stride;
        for (uint32_t x = 0; x < width * 2u; x += 4) {
            const volatile uint8_t *s = row + (turns ? width * 2u - 4u - x : x);
            d[x] = s[turns ? 3 : 1]; d[x + 1] = s[0];
            d[x + 2] = s[turns ? 1 : 3]; d[x + 3] = s[2];
        }
    }
    return 0;
}
static uint8_t channel(int q8)
{
    if (q8 <= 0) return 0;
    if (q8 >= 255 * 256) return 255;
    return (uint8_t)((q8 + 128) / 256);
}
static int scaled_valid(const volatile uint8_t *source, size_t bytes,
                         uint32_t width, uint32_t height, uint32_t stride,
                         const AhvYuyvSurface *out, unsigned turns,
                         uint32_t output_bpp)
{
    return out && (turns == 0 || turns == 2) && !(width & 1u) &&
        valid(source, bytes, width, height, stride, 2) &&
        valid_geometry(out->pixels, out->bytes, out->width, out->height,
                       out->stride, output_bpp, 1600, 1200) &&
        ((out->width <= width && out->height <= height) ||
         (output_bpp == 2 && out->width == 1600 && out->height == 1200 &&
          width == 640 && height == 480)) &&
        separate(source, bytes, out->pixels, out->bytes);
}
static uint32_t source_x(uint32_t x, uint32_t width, uint32_t out_width, unsigned turns)
{
    uint32_t sx = x * width / out_width;
    return turns ? width - 1u - sx : sx;
}
static int uyvy_to_yuyv_scaled(const volatile uint8_t *source, size_t bytes,
                             uint32_t width, uint32_t height, uint32_t stride,
                             const AhvYuyvSurface *out, unsigned turns, int video_range)
{
    if (!scaled_valid(source, bytes, width, height, stride, out, turns, 2) ||
        (out->width & 1u)) return -1;
    for (uint32_t y = 0; y < out->height; ++y) {
        uint32_t sy = y * height / out->height;
        const volatile uint8_t *row = source + (size_t)(turns ? height - 1u - sy : sy) * stride;
        volatile uint8_t *d = out->pixels + (size_t)y * out->stride;
        for (uint32_t x = 0; x < out->width; x += 2) {
            uint32_t ax = source_x(x, width, out->width, turns);
            uint32_t bx = source_x(x + 1, width, out->width, turns);
            const volatile uint8_t *a = row + (ax & ~1u) * 2u;
            const volatile uint8_t *b = row + (bx & ~1u) * 2u;
            d[x * 2] = a[(ax & 1u) ? 3 : 1];
            d[x * 2 + 1] = (uint8_t)(((unsigned)a[0] + b[0] + 1) / 2);
            d[x * 2 + 2] = b[(bx & 1u) ? 3 : 1];
            d[x * 2 + 3] = (uint8_t)(((unsigned)a[2] + b[2] + 1) / 2);
            if (video_range) {
                d[x * 2] = (uint8_t)(16 + (d[x * 2] * 219u + 127) / 255);
                d[x * 2 + 2] = (uint8_t)(16 + (d[x * 2 + 2] * 219u + 127) / 255);
                d[x * 2 + 1] = (uint8_t)(16 + (d[x * 2 + 1] * 224u + 127) / 255);
                d[x * 2 + 3] = (uint8_t)(16 + (d[x * 2 + 3] * 224u + 127) / 255);
            }
        }
    }
    return 0;
}
int ahv_uyvy_to_yuyv_scaled(const volatile uint8_t *source, size_t bytes,
                             uint32_t width, uint32_t height, uint32_t stride,
                             const AhvYuyvSurface *out, unsigned turns)
{
    return uyvy_to_yuyv_scaled(source, bytes, width, height, stride, out, turns, 0);
}
int ahv_uyvy_to_yuyv_video_scaled(const volatile uint8_t *source, size_t bytes,
                                   uint32_t width, uint32_t height, uint32_t stride,
                                   const AhvYuyvSurface *out, unsigned turns)
{
    return uyvy_to_yuyv_scaled(source, bytes, width, height, stride, out, turns, 1);
}
int ahv_uyvy_to_bgra_scaled(const volatile uint8_t *source, size_t bytes,
                             uint32_t width, uint32_t height, uint32_t stride,
                             const AhvBgraSurface *out, unsigned turns)
{
    /* These two surface types have the same fields; copy them explicitly. */
    AhvYuyvSurface layout = {0};
    if (out) layout = (AhvYuyvSurface){out->pixels, out->bytes, out->width,
                                      out->height, out->stride};
    if (!scaled_valid(source, bytes, width, height, stride, out ? &layout : 0, turns, 4))
        return -1;
    for (uint32_t y = 0; y < out->height; ++y) {
        uint32_t sy = y * height / out->height;
        const volatile uint8_t *row = source + (size_t)(turns ? height - 1u - sy : sy) * stride;
        volatile uint8_t *d = out->pixels + (size_t)y * out->stride;
        for (uint32_t x = 0; x < out->width; ++x) {
            uint32_t sx = source_x(x, width, out->width, turns);
            const volatile uint8_t *s = row + (sx & ~1u) * 2u;
            int u = (int)s[0] - 128, v = (int)s[2] - 128;
            int luma = (int)s[(sx & 1u) ? 3 : 1] * 256;
            d[x * 4] = channel(luma + 454 * u);
            d[x * 4 + 1] = channel(luma - 88 * u - 183 * v);
            d[x * 4 + 2] = channel(luma + 359 * v);
            d[x * 4 + 3] = 255;
        }
    }
    return 0;
}
static int yuyv_to_bgra_scaled(const AhvYuyvSurface *in, const AhvBgraSurface *out,
                               int video_range)
{
    if (!in || !out || (in->width & 1u) ||
        !valid_geometry(in->pixels, in->bytes, in->width, in->height,
                        in->stride, 2, 1600, 1200) ||
        !valid(out->pixels, out->bytes, out->width, out->height, out->stride, 4) ||
        out->width > in->width || out->height > in->height ||
        !separate(in->pixels, in->bytes, out->pixels, out->bytes)) return -1;
    for (uint32_t y = 0; y < out->height; ++y) {
        const volatile uint8_t *row = in->pixels + (size_t)(y * in->height / out->height) * in->stride;
        volatile uint8_t *d = out->pixels + (size_t)y * out->stride;
        for (uint32_t x = 0; x < out->width; ++x) {
            uint32_t sx = x * in->width / out->width;
            const volatile uint8_t *s = row + (sx & ~1u) * 2u;
            int u = (int)s[1] - 128, v = (int)s[3] - 128;
            int luma = (int)s[(sx & 1u) ? 2 : 0];
            luma = video_range ? (luma - 16) * 298 : luma * 256;
            d[x * 4] = channel(luma + (video_range ? 516 : 454) * u);
            d[x * 4 + 1] = channel(luma - (video_range ? 100 : 88) * u - (video_range ? 208 : 183) * v);
            d[x * 4 + 2] = channel(luma + (video_range ? 409 : 359) * v);
            d[x * 4 + 3] = 255;
        }
    }
    return 0;
}
int ahv_yuyv_to_bgra_scaled(const AhvYuyvSurface *in, const AhvBgraSurface *out)
{
    return yuyv_to_bgra_scaled(in, out, 0);
}
int ahv_yuyv_video_to_bgra_scaled(const AhvYuyvSurface *in, const AhvBgraSurface *out)
{
    return yuyv_to_bgra_scaled(in, out, 1);
}
int ahv_bgra_to_bgra_scaled(const AhvBgraSurface *in, const AhvBgraSurface *out)
{
    if (!in || !out ||
        !valid(in->pixels, in->bytes, in->width, in->height, in->stride, 4) ||
        !valid(out->pixels, out->bytes, out->width, out->height, out->stride, 4) ||
        out->width > in->width || out->height > in->height ||
        !separate(in->pixels, in->bytes, out->pixels, out->bytes)) return -1;
    for (uint32_t y = 0; y < out->height; ++y) {
        const volatile uint8_t *row = in->pixels + (size_t)(y * in->height / out->height) * in->stride;
        volatile uint8_t *d = out->pixels + (size_t)y * out->stride;
        for (uint32_t x = 0; x < out->width; ++x) {
            const volatile uint8_t *s = row + (x * in->width / out->width) * 4u;
            for (unsigned n = 0; n < 4; ++n) d[x * 4 + n] = s[n];
        }
    }
    return 0;
}
