/* SPDX-License-Identifier: MIT */
#include "framebuffer_console.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static uint32_t at(const uint8_t *pixels, size_t stride, size_t x, size_t y)
{
    const uint8_t *p = pixels + y * stride + x * 4u;
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void test_glyph_newline_padding_and_guard(void)
{
    enum { WIDTH = 13, HEIGHT = 24, STRIDE = 60, BUFFER = HEIGHT * STRIDE };
    uint8_t memory[BUFFER + 16];
    AhvFbConsole console;
    memset(memory, 0xa5, sizeof memory);
    assert(ahv_fbcon_init(&console, memory, WIDTH, HEIGHT, STRIDE, BUFFER,
                           1, 0xff123456, 0xff010203));
    ahv_fbcon_clear(&console);
    assert(at(memory, STRIDE, 0, 0) == 0xff010203);
    assert(memory[WIDTH * 4] == 0xa5); /* Row padding is not pixels. */
    ahv_fbcon_write(&console, "A\n0");
    assert(at(memory, STRIDE, 0, 0) == 0xff010203);
    assert(at(memory, STRIDE, 1, 0) == 0xff123456); /* A row 0: .###. */
    assert(at(memory, STRIDE, 3, 3) == 0xff123456); /* A crossbar. */
    assert(at(memory, STRIDE, 5, 0) == 0xff010203); /* Cell spacing. */
    assert(at(memory, STRIDE, 1, 8) == 0xff123456); /* 0 on next row. */
    assert(at(memory, STRIDE, 0, 8) == 0xff010203);
    assert(console.cursor_column == 1 && console.cursor_row == 1);
    for (size_t y = 0; y < HEIGHT; ++y) {
        for (size_t x = WIDTH * 4; x < STRIDE; ++x)
            assert(memory[y * STRIDE + x] == 0xa5);
    }
    for (size_t i = BUFFER; i < sizeof memory; ++i) assert(memory[i] == 0xa5);
}

static void test_scaled_wrap_and_clip(void)
{
    enum { WIDTH = 24, HEIGHT = 32, STRIDE = 100, BUFFER = HEIGHT * STRIDE };
    uint8_t memory[BUFFER + 8];
    AhvFbConsole console;
    memset(memory, 0x5a, sizeof memory);
    assert(ahv_fbcon_init(&console, memory, WIDTH, HEIGHT, STRIDE, BUFFER,
                           2, 0x00abcdef, 0x00000000));
    ahv_fbcon_clear(&console);
    ahv_fbcon_write(&console, "A1B"); /* Third cell wraps to row 2. */
    assert(at(memory, STRIDE, 2, 0) == 0x00abcdef);
    assert(at(memory, STRIDE, 3, 1) == 0x00abcdef);
    assert(at(memory, STRIDE, 14, 2) == 0x00abcdef); /* 1 in column 2. */
    assert(at(memory, STRIDE, 2, 16) == 0x00abcdef); /* B on next row. */
    ahv_fbcon_write(&console, "CDEFG");
    assert(console.cursor_row == console.rows);
    for (size_t i = BUFFER; i < sizeof memory; ++i) assert(memory[i] == 0x5a);
}

static void test_invalid_layout_and_exact_capacity(void)
{
    uint8_t memory[192];
    AhvFbConsole console;
    assert(!ahv_fbcon_init(0, memory, 6, 8, 24, 64, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, 0, 6, 8, 24, 64, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, 6, 8, 24, 64, 0, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, 5, 8, 24, 64, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, 6, 7, 24, 64, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, 6, 8, 23, 64, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, 6, 8, 24, 191, 1, 1, 0));
    assert(!ahv_fbcon_init(&console, memory, UINT32_MAX, UINT32_MAX,
                            UINT32_MAX, 64, 1, 1, 0));
    assert(ahv_fbcon_init(&console, memory, 6, 8, 24, 192, 1, 1, 0));
    ahv_fbcon_write(&console, 0);
}

int main(void)
{
    test_glyph_newline_padding_and_guard();
    test_scaled_wrap_and_clip();
    test_invalid_layout_and_exact_capacity();
    puts("FRAMEBUFFER_CONSOLE_PASS");
    return 0;
}
