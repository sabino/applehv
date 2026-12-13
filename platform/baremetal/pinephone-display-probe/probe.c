/* SPDX-License-Identifier: MIT
 * Original CPU-copy diagnostic for the partial PinePhone RAM scanout.
 * No XNU, A64 panel controller or physical-device initialization runs here.
 */
#include <stdint.h>
#include "display.h"
#define WIDTH 320u
#define HEIGHT 480u
#define SRC_WORDS 324u
#define GUARD 0x5a5aa5a5u
static volatile uint32_t *const source_memory = (void *)0x56000000u;
static volatile uint32_t *const framebuffer = (void *)0x57e00000u;
static void puts_uart(const char *s)
{
    while (*s) *(volatile uint32_t *)0x01c28000u = (unsigned char)*s++;
}
static uint32_t pixel(uint32_t x, uint32_t y)
{
    if (y < HEIGHT / 2u) return x < WIDTH / 2u ? 0x00ff0000u : 0x0000ff00u;
    return x < WIDTH / 2u ? 0x000000ffu : 0x00ffffffu;
}
void fault_main(void) { puts_uart("NATIVE_DISPLAY_FAULT\n"); }
void irq_main(void) { fault_main(); }
void probe_main(void)
{
    uint32_t cpsr;
    __asm__ volatile("mrs %0, cpsr" : "=r"(cpsr));
    if ((cpsr & 0xffu) != 0xd3u) { fault_main(); return; }
    puts_uart("NATIVE_DISPLAY_A32_BEGIN\n");
    for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < SRC_WORDS; ++x)
            source_memory[y * SRC_WORDS + x] = x < WIDTH ? pixel(x,y) : GUARD;
        for (uint32_t x = 0; x < WIDTH; ++x) framebuffer[y * WIDTH + x] = GUARD;
    }
    *(volatile uint32_t *)0x57dffffcu = GUARD;
    framebuffer[WIDTH * HEIGHT] = GUARD;
    AhvDisplaySurface source = {(void *)source_memory, WIDTH, HEIGHT,
                                SRC_WORDS * 4u, SRC_WORDS * HEIGHT * 4u,
                                AHV_DISPLAY_PIXEL_XRGB8888};
    AhvDisplaySurface destination = {(void *)framebuffer, WIDTH, HEIGHT,
                                     WIDTH * 4u, WIDTH * HEIGHT * 4u,
                                     AHV_DISPLAY_PIXEL_XRGB8888};
    if (ahv_display_present(&source,&destination) != AHV_DISPLAY_OK) {
        puts_uart("NATIVE_DISPLAY_FAIL_COPY\n"); return;
    }
    /* Reject invalid input without changing the successfully copied frame. */
    source.stride_bytes = 4u;
    if (ahv_display_present(&source,&destination) == AHV_DISPLAY_OK) {
        puts_uart("NATIVE_DISPLAY_FAIL_REJECTION\n"); return;
    }
    for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x)
            if (framebuffer[y * WIDTH + x] != pixel(x,y)) {
                puts_uart("NATIVE_DISPLAY_FAIL_PIXEL\n"); return;
            }
        for (uint32_t x = WIDTH; x < SRC_WORDS; ++x)
            if (source_memory[y * SRC_WORDS + x] != GUARD) {
                puts_uart("NATIVE_DISPLAY_FAIL_PADDING\n"); return;
            }
    }
    if (*(volatile uint32_t *)0x57dffffcu != GUARD ||
        framebuffer[WIDTH * HEIGHT] != GUARD) {
        puts_uart("NATIVE_DISPLAY_FAIL_GUARD\n"); return;
    }
    __asm__ volatile("dsb sy" ::: "memory");
    puts_uart("NATIVE_DISPLAY_A32_PASS\n");
}
