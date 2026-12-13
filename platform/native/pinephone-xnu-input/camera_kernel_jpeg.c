/* SPDX-License-Identifier: MIT */
#include "camera_kernel_jpeg.h"

/* ITU-T T.81, annexes A/B/C/F, describes the mathematical transform and
 * baseline stream. This implementation uses our own uniform quantizers and
 * deliberately simple canonical Huffman tables, not any vendor's codec.
 * basis[k][x] = round(8192 * C(k)/2 * cos((2*x+1)*k*pi/16)). */
static const int16_t basis[8][8] = {
    {2896, 2896, 2896, 2896, 2896, 2896, 2896, 2896},
    {4017, 3406, 2276, 799, -799, -2276, -3406, -4017},
    {3784, 1567, -1567, -3784, -3784, -1567, 1567, 3784},
    {3406, -799, -4017, -2276, 2276, 4017, 799, -3406},
    {2896, -2896, -2896, 2896, 2896, -2896, -2896, 2896},
    {2276, -4017, 799, 3406, -3406, -799, 4017, -2276},
    {1567, -3784, 3784, -1567, -1567, 3784, -3784, 1567},
    {799, -2276, 3406, -4017, 4017, -3406, 2276, -799}
};
typedef struct {
    volatile uint8_t *out;
    size_t capacity, used;
    uint32_t bits, bit_count;
    int failed;
} Writer;

static void byte(Writer *w, uint32_t value)
{
    if (w->used == w->capacity) { w->failed = 1; return; }
    if (!w->failed) w->out[w->used++] = (uint8_t)value;
}
static void word(Writer *w, uint32_t value)
{
    byte(w, value >> 8); byte(w, value);
}
static void marker(Writer *w, uint32_t value)
{
    byte(w, 255); byte(w, value);
}
static void bits(Writer *w, uint32_t value, unsigned count)
{
    /* Callers emit at most eleven bits; at most seven remain buffered. */
    w->bits = (w->bits << count) | (value & ((1u << count) - 1));
    w->bit_count += count;
    while (w->bit_count >= 8) {
        w->bit_count -= 8;
        unsigned b = (w->bits >> w->bit_count) & 255;
        byte(w, b);
        if (b == 255) byte(w, 0);
    }
}
static unsigned magnitude(int value)
{
    unsigned n = (unsigned)(value < 0 ? -value : value), count = 0;
    while (n) { n >>= 1; ++count; }
    return count;
}
static void amplitude(Writer *w, int value, unsigned count)
{
    bits(w, (uint32_t)(value < 0 ? value - 1 : value), count);
}
static int round_div(int value, int divisor)
{
    return value < 0 ? -((-value + divisor / 2) / divisor) :
                      (value + divisor / 2) / divisor;
}
static int sample(const AhvYuyvSurface *in, unsigned x, unsigned y,
                   unsigned component, int full_range)
{
    if (x >= in->width) x = in->width - 1;
    if (y >= in->height) y = in->height - 1;
    const volatile uint8_t *p = in->pixels + (size_t)y * in->stride + (x & ~1u) * 2;
    int value = p[component == 0 ? ((x & 1) ? 2 : 0) : (component == 1 ? 1 : 3)];
    if (!full_range) value = component ?
        128 + round_div((value - 128) * 255, 224) :
        round_div((value - 16) * 255, 219);
    if (value < 0) value = 0;
    if (value > 255) value = 255;
    return value - 128;
}
static void transform(const AhvYuyvSurface *in, unsigned ox, unsigned oy,
                       unsigned component, int full_range, int quant,
                       int16_t coefficients[64])
{
    int16_t rows[64];
    for (unsigned y = 0; y < 8; ++y) {
        int16_t pixels[8];
        for (unsigned x = 0; x < 8; ++x)
            pixels[x] = (int16_t)sample(in, ox + x * (component ? 2 : 1),
                                        oy + y, component, full_range);
        for (unsigned k = 0; k < 8; ++k) {
            int sum = 0;
            for (unsigned x = 0; x < 8; ++x) sum += pixels[x] * basis[k][x];
            rows[y * 8 + k] = (int16_t)round_div(sum, 8192);
        }
    }
    for (unsigned v = 0; v < 8; ++v)
        for (unsigned u = 0; u < 8; ++u) {
            int sum = 0;
            for (unsigned y = 0; y < 8; ++y) sum += rows[y * 8 + u] * basis[v][y];
            coefficients[v * 8 + u] = (int16_t)round_div(round_div(sum, 8192), quant);
        }
}
static void block(Writer *w, const int16_t coefficients[64], int *previous)
{
    int dc = coefficients[0], difference = dc - *previous;
    *previous = dc;
    unsigned category = magnitude(difference);
    if (category > 11) { w->failed = 1; return; }
    bits(w, category, 4); amplitude(w, difference, category);
    unsigned run = 0;
    /* Generate the zigzag from its diagonal coordinates instead of copying
     * a lookup table. DC is the first point and was emitted above. */
    for (unsigned diagonal = 1; diagonal <= 14; ++diagonal) {
        unsigned first = diagonal > 7 ? diagonal - 7 : 0;
        unsigned last = diagonal < 7 ? diagonal : 7;
        for (unsigned step = first; step <= last; ++step) {
            unsigned x = (diagonal & 1) ? diagonal - step : step;
            unsigned y = diagonal - x;
            int value = coefficients[y * 8 + x];
            if (!value) { ++run; continue; }
            while (run >= 16) { bits(w, 1, 8); run -= 16; }
            category = magnitude(value);
            if (category > 10) { w->failed = 1; return; }
            bits(w, 2 + run * 10 + category - 1, 8);
            amplitude(w, value, category); run = 0;
        }
    }
    if (run) bits(w, 0, 8);
}
static void header(Writer *w, unsigned width, unsigned height)
{
    marker(w, 0xd8);
    /* JFIF identifies the three-component stream as YCbCr. */
    marker(w, 0xe0); word(w, 16);
    const uint8_t jfif[] = {'J','F','I','F',0,1,1,0,0,1,0,1,0,0};
    for (unsigned i = 0; i < sizeof(jfif); ++i) byte(w, jfif[i]);
    marker(w, 0xdb); word(w, 132);
    for (unsigned table = 0; table < 2; ++table) {
        byte(w, table);
        for (unsigned i = 0; i < 64; ++i) byte(w, table ? 24 : 16);
    }
    marker(w, 0xc0); word(w, 17); byte(w, 8);
    word(w, height); word(w, width); byte(w, 3);
    for (unsigned c = 1; c <= 3; ++c) {
        byte(w, c); byte(w, c == 1 ? 0x21 : 0x11); byte(w, c == 1 ? 0 : 1);
    }
    /* Twelve DC symbols have four-bit canonical codes. All 162 valid AC
     * symbols have eight-bit canonical codes. Neither table assigns an
     * all-ones code, which leaves the required entropy padding unambiguous. */
    marker(w, 0xc4); word(w, 210);
    byte(w, 0);
    for (unsigned i = 1; i <= 16; ++i) byte(w, i == 4 ? 12 : 0);
    for (unsigned i = 0; i < 12; ++i) byte(w, i);
    byte(w, 0x10);
    for (unsigned i = 1; i <= 16; ++i) byte(w, i == 8 ? 162 : 0);
    byte(w, 0); byte(w, 0xf0);
    for (unsigned run = 0; run < 16; ++run)
        for (unsigned category = 1; category <= 10; ++category)
            byte(w, run * 16 + category);
    marker(w, 0xda); word(w, 12); byte(w, 3);
    for (unsigned c = 1; c <= 3; ++c) { byte(w, c); byte(w, 0); }
    byte(w, 0); byte(w, 63); byte(w, 0);
}
int ahv_camera_kernel_jpeg_encode(const AhvYuyvSurface *in, uint32_t format,
                                 volatile uint8_t *out, size_t capacity,
                                 size_t *written)
{
    if (!written) return AHV_JPEG_ARGUMENT;
    *written = 0;
    if (!in || !in->pixels || !out || !capacity ||
        (format != AHV_JPEG_YUVS && format != AHV_JPEG_YUVF) ||
        !in->width || !in->height || (in->width & 1) ||
        in->width > 1600 || in->height > 1200 ||
        in->stride < in->width * 2 || in->stride >= in->width * 2 + 64 ||
        in->bytes < (uint64_t)(in->height - 1) * in->stride + in->width * 2 ||
        (uintptr_t)in->pixels > UINTPTR_MAX - in->bytes ||
        (uintptr_t)out > UINTPTR_MAX - capacity ||
        ((uintptr_t)out < (uintptr_t)in->pixels + in->bytes &&
         (uintptr_t)in->pixels < (uintptr_t)out + capacity)) return AHV_JPEG_ARGUMENT;
    Writer w = {.out = out, .capacity = capacity};
    header(&w, in->width, in->height);
    int previous[3] = {0,0,0};
    for (unsigned y = 0; y < in->height && !w.failed; y += 8)
        for (unsigned x = 0; x < in->width && !w.failed; x += 16) {
            int16_t coefficients[64];
            for (unsigned b = 0; b < 4 && !w.failed; ++b) {
                unsigned component = b < 2 ? 0 : b - 1;
                transform(in, x + (b == 1 ? 8 : 0), y, component,
                          format == AHV_JPEG_YUVF, component ? 24 : 16, coefficients);
                block(&w, coefficients, &previous[component]);
            }
        }
    if (w.bit_count) bits(&w, (1u << (8 - w.bit_count)) - 1, 8 - w.bit_count);
    marker(&w, 0xd9);
    if (w.failed) return AHV_JPEG_CAPACITY;
    *written = w.used;
    return 0;
}
