/* SPDX-License-Identifier: MIT */
#ifndef AHV_BOOT_MENU_H
#define AHV_BOOT_MENU_H
#include <stddef.h>
#include <stdint.h>

#define AHV_MENU_MAX_ENTRIES 4u
#define AHV_MENU_COUNTDOWN_MS 12000u
#define AHV_MENU_WIDTH 720u
#define AHV_MENU_HEIGHT 1440u

typedef struct {
    uint32_t id;
    const char *title;
    const char *detail;
    uint16_t version[3];
    uint16_t preference;
    uint8_t ready;
    uint8_t recovery;
} AhvMenuEntry;
typedef enum { AHV_MENU_TICK, AHV_MENU_UP, AHV_MENU_DOWN,
    AHV_MENU_CONFIRM, AHV_MENU_RECOVERY, AHV_MENU_INTERACT } AhvMenuEvent;
typedef struct {
    const AhvMenuEntry *entries;
    size_t count, selected, recovery;
    uint64_t started_ms, last_ms;
    uint32_t choice;
    uint8_t paused, committed;
} AhvMenu;

/* Start only after the display backend is ready to publish the first frame. */
int ahv_menu_init(AhvMenu *menu, const AhvMenuEntry *entries, size_t count,
                  uint64_t now_ms);
uint32_t ahv_menu_update(AhvMenu *menu, AhvMenuEvent event, uint64_t now_ms);
uint32_t ahv_menu_seconds(const AhvMenu *menu);
/* Fixed physical layout; reject insufficient capacity before touching pixels. */
int ahv_menu_render(const AhvMenu *menu, uint32_t *pixels, size_t capacity_words,
                    size_t stride_words);
#endif
