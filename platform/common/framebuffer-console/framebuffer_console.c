/* SPDX-License-Identifier: MIT */
/* Original compact 5x7 diagnostic font and bounded XRGB8888 renderer. */
#include "framebuffer_console.h"

#include <limits.h>

/* Each low five bits are one row, leftmost pixel in bit 4. */
static const uint8_t letters[26][7] = {
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
    {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17},
    {31,4,4,4,4,4,31}, {7,2,2,2,18,18,12},
    {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17},
    {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4},
    {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31},
};
static const uint8_t digits[10][7] = {
    {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
    {14,17,1,2,4,8,31}, {30,1,1,14,1,1,30},
    {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
    {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
};
static const uint8_t blank[7] = {0,0,0,0,0,0,0};
static const uint8_t question[7] = {14,17,1,2,4,0,4};

static const uint8_t *glyph(char c)
{
    static const uint8_t dot[7] = {0,0,0,0,0,12,12};
    static const uint8_t colon[7] = {0,12,12,0,12,12,0};
    static const uint8_t dash[7] = {0,0,0,31,0,0,0};
    static const uint8_t underscore[7] = {0,0,0,0,0,0,31};
    static const uint8_t slash[7] = {1,1,2,4,8,16,16};
    static const uint8_t plus[7] = {0,4,4,31,4,4,0};
    static const uint8_t equals[7] = {0,0,31,0,31,0,0};
    static const uint8_t bang[7] = {4,4,4,4,4,0,4};
    static const uint8_t left_paren[7] = {2,4,8,8,8,4,2};
    static const uint8_t right_paren[7] = {8,4,2,2,2,4,8};
    static const uint8_t left_bracket[7] = {14,8,8,8,8,8,14};
    static const uint8_t right_bracket[7] = {14,2,2,2,2,2,14};
    static const uint8_t hash[7] = {10,10,31,10,31,10,10};
    static const uint8_t percent[7] = {25,25,2,4,8,19,19};
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[(unsigned)(c - 'A')];
    if (c >= '0' && c <= '9') return digits[(unsigned)(c - '0')];
    switch (c) {
    case ' ': return blank;
    case '.': return dot;
    case ':': return colon;
    case '-': return dash;
    case '_': return underscore;
    case '/': return slash;
    case '+': return plus;
    case '=': return equals;
    case '!': return bang;
    case '(': return left_paren;
    case ')': return right_paren;
    case '[': return left_bracket;
    case ']': return right_bracket;
    case '#': return hash;
    case '%': return percent;
    default: return question;
    }
}

static void pixel(AhvFbConsole *console, uint32_t x, uint32_t y,
                  uint32_t xrgb)
{
    size_t offset = (size_t)y * console->stride_bytes + (size_t)x * 4u;
    console->pixels[offset] = (uint8_t)xrgb;
    console->pixels[offset + 1] = (uint8_t)(xrgb >> 8);
    console->pixels[offset + 2] = (uint8_t)(xrgb >> 16);
    console->pixels[offset + 3] = (uint8_t)(xrgb >> 24);
}

bool ahv_fbcon_init(AhvFbConsole *console, void *pixels,
                    uint32_t width, uint32_t height, uint32_t stride_bytes,
                    size_t capacity_bytes, uint32_t scale,
                    uint32_t foreground_xrgb, uint32_t background_xrgb)
{
    size_t last_end;
    if (console == 0 || pixels == 0 || scale == 0 ||
        scale > UINT32_MAX / 8u || width < 6u * scale ||
        height < 8u * scale || (uint64_t)width * 4u > stride_bytes) {
        return false;
    }
    if ((size_t)(height - 1u) > (SIZE_MAX - (size_t)width * 4u) / stride_bytes) {
        return false;
    }
    last_end = (size_t)(height - 1u) * stride_bytes + (size_t)width * 4u;
    if (last_end > capacity_bytes) return false;
    *console = (AhvFbConsole){
        .pixels = pixels, .width = width, .height = height,
        .stride_bytes = stride_bytes, .capacity_bytes = capacity_bytes,
        .scale = scale, .columns = width / (6u * scale),
        .rows = height / (8u * scale),
        .foreground_xrgb = foreground_xrgb,
        .background_xrgb = background_xrgb,
    };
    return true;
}

void ahv_fbcon_clear(AhvFbConsole *console)
{
    if (console == 0 || console->pixels == 0) return;
    for (uint32_t y = 0; y < console->height; ++y) {
        for (uint32_t x = 0; x < console->width; ++x) {
            pixel(console, x, y, console->background_xrgb);
        }
    }
    console->cursor_column = 0;
    console->cursor_row = 0;
}

void ahv_fbcon_putc(AhvFbConsole *console, char character)
{
    if (console == 0 || console->pixels == 0) return;
    if (character == '\r') {
        console->cursor_column = 0;
        return;
    }
    if (character == '\n') {
        console->cursor_column = 0;
        if (console->cursor_row < console->rows) ++console->cursor_row;
        return;
    }
    if (console->cursor_column == console->columns) {
        console->cursor_column = 0;
        if (console->cursor_row < console->rows) ++console->cursor_row;
    }
    if (console->cursor_row >= console->rows) return;
    const uint8_t *shape = glyph(character);
    uint32_t base_x = console->cursor_column * 6u * console->scale;
    uint32_t base_y = console->cursor_row * 8u * console->scale;
    for (uint32_t gy = 0; gy < 8; ++gy) {
        for (uint32_t gx = 0; gx < 6; ++gx) {
            bool ink = gy < 7 && gx < 5 && (shape[gy] & (1u << (4u - gx)));
            uint32_t color = ink ? console->foreground_xrgb :
                                   console->background_xrgb;
            for (uint32_t sy = 0; sy < console->scale; ++sy) {
                for (uint32_t sx = 0; sx < console->scale; ++sx) {
                    pixel(console, base_x + gx * console->scale + sx,
                          base_y + gy * console->scale + sy, color);
                }
            }
        }
    }
    ++console->cursor_column;
}

void ahv_fbcon_write(AhvFbConsole *console, const char *text)
{
    if (text == 0) return;
    while (*text != '\0') ahv_fbcon_putc(console, *text++);
}
