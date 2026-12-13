/* SPDX-License-Identifier: MIT */
#include <stdint.h>
#include <stddef.h>

/* Only the already validated physical 720x1440 XRGB8888 handoff layout. */
static int draw_boot_logo(volatile uint32_t *fb, uint32_t width,
                         uint32_t height, uint32_t stride, uint32_t allocation,
                         const uint8_t *logo, uint32_t expected_hash)
{
    if (!fb || !logo || width != 720 || height != 1440 || stride != 2880 ||
        allocation < 720u * 1440u * 4u) return 0;
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < 96u * 160u; ++i)
        hash = (hash ^ logo[i]) * 16777619u;
    if (hash != expected_hash) return 0;
    for (uint32_t i = 0; i < 720u * 1440u; ++i) fb[i] = 0xff000000u;
    /* Integer 2x duplication preserves every decoded shade and the asset's
     * original transparent padding. Center the full original image rectangle. */
    for (uint32_t y = 0; y < 320; ++y)
        for (uint32_t x = 0; x < 192; ++x) {
            uint32_t grey = logo[(y / 2) * 96 + x / 2];
            fb[(560 + y) * 720 + 264 + x] = 0xff000000u | grey * 0x010101u;
        }
    return 1;
}
