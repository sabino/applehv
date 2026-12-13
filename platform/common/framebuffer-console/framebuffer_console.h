/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_FRAMEBUFFER_CONSOLE_H
#define APPLEHV_FRAMEBUFFER_CONSOLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Caller-owned little-endian XRGB8888 buffer; all color bytes are preserved. */
typedef struct {
    uint8_t *pixels;
    uint32_t width;
    uint32_t height;
    uint32_t stride_bytes;
    size_t capacity_bytes;
    uint32_t scale;
    uint32_t columns;
    uint32_t rows;
    uint32_t cursor_column;
    uint32_t cursor_row;
    uint32_t foreground_xrgb;
    uint32_t background_xrgb;
} AhvFbConsole;

/* Requires at least one complete scaled 6x8 character cell. */
bool ahv_fbcon_init(AhvFbConsole *console, void *pixels,
                    uint32_t width, uint32_t height, uint32_t stride_bytes,
                    size_t capacity_bytes, uint32_t scale,
                    uint32_t foreground_xrgb, uint32_t background_xrgb);

/* Clears visible pixels, preserves row padding, and resets the cursor. */
void ahv_fbcon_clear(AhvFbConsole *console);

/* Newline and carriage return are supported. Text past the last row clips. */
void ahv_fbcon_putc(AhvFbConsole *console, char character);
void ahv_fbcon_write(AhvFbConsole *console, const char *text);

#endif
