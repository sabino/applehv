/* SPDX-License-Identifier: MIT */
#ifndef AHV_BOOT_MENU_RUN_H
#define AHV_BOOT_MENU_RUN_H
#include "menu.h"
typedef struct { unsigned x, y, width, height; } AhvMenuRect;
typedef struct { AhvMenuRect rects[3]; unsigned count; } AhvMenuDamage;
typedef struct {
    void *context;
    uint32_t *pixels;
    size_t capacity_words, stride_words;
    uint64_t (*now_ms)(void *context);
    AhvMenuEvent (*poll_event)(void *context);
    int (*publish)(void *context, const AhvMenuDamage *damage);
    void (*wait_ms)(void *context, uint32_t milliseconds);
} AhvMenuBackend;
/* Zero means backend failure: caller must enter its existing recovery route.
 * The backend owns panel initialization, cache publication and button debounce.
 * pixels must be a private back buffer, distinct from the panel scanout.
 * Publish copies only the supplied complete regions to scanout. Unchanged
 * ticks do not publish; wait_ms must service any backend watchdog independently.
 * This routine starts the 12 seconds only after publishing the first frame.
 */
uint32_t ahv_menu_run(const AhvMenuEntry *entries, size_t count,
                      const AhvMenuBackend *backend);
/* Validate every region and disjoint full-sized buffers before copying any
 * pixels. Both buffers use the same stride; row padding is never touched. */
int ahv_menu_copy_damage(uint32_t *front, size_t front_capacity,
                         const uint32_t *back, size_t back_capacity,
                         size_t stride, const AhvMenuDamage *damage);
#endif
