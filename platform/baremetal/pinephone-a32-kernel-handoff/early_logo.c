/* SPDX-License-Identifier: MIT
 * A64 initializer hook, linked into the obsolete diagnostic pattern's space.
 * Called before the existing backlight/panel initialization and cache clean.
 * Its only external dependency publishes the already allocated framebuffers.
 */
#include "logo.h"

extern void display_clean_buffers(void);

void ahv_early_boot_logo(void)
{
    volatile uint32_t *fb = (volatile uint32_t *)0x47c00000u;
    if (!draw_boot_logo(fb, 720, 1440, 2880, 0x3f5000,
                        (const uint8_t *)0x43008000u, 0x6ce35abcu)) {
        /* Missing cosmetic asset: black screen, continue normal boot. */
        for (uint32_t i = 0; i < 720u * 1440u; ++i) fb[i] = 0xff000000u;
    }
    display_clean_buffers();
}
