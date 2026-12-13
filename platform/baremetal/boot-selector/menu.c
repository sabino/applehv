/* SPDX-License-Identifier: MIT */
#include "menu.h"

static int later(const AhvMenuEntry *a, const AhvMenuEntry *b)
{
    for (size_t i = 0; i < 3; ++i) {
        if (a->version[i] != b->version[i]) return a->version[i] > b->version[i];
    }
    return a->preference > b->preference;
}

static int label(const char *s)
{
    if (!s) return 0;
    for (size_t i = 0; i < 30; ++i) {
        if (!s[i]) return i != 0;
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126) return 0;
    }
    return 0;
}

int ahv_menu_init(AhvMenu *m, const AhvMenuEntry *entries, size_t count,
                  uint64_t now)
{
    if (!m || !entries || !count || count > AHV_MENU_MAX_ENTRIES) return 0;
    size_t recovery = count, selected = count;
    for (size_t i = 0; i < count; ++i) {
        const AhvMenuEntry *e = entries + i;
        if (!e->id || !label(e->title) || !label(e->detail) ||
            e->ready > 1 || e->recovery > 1) return 0;
        for (size_t j = 0; j < i; ++j) if (e->id == entries[j].id) return 0;
        if (e->recovery) {
            if (recovery != count || !e->ready) return 0;
            recovery = i;
        } else if (e->ready && (selected == count || later(e, entries + selected))) {
            selected = i;
        }
    }
    if (recovery == count) return 0;
    *m = (AhvMenu){ .entries = entries, .count = count,
        .selected = selected == count ? recovery : selected, .recovery = recovery,
        .started_ms = now, .last_ms = now };
    return 1;
}

uint32_t ahv_menu_seconds(const AhvMenu *m)
{
    if (!m || !m->entries || m->paused || m->committed) return 0;
    uint64_t elapsed = m->last_ms - m->started_ms;
    if (elapsed >= AHV_MENU_COUNTDOWN_MS) return 0;
    return (uint32_t)((AHV_MENU_COUNTDOWN_MS - elapsed + 999u) / 1000u);
}

uint32_t ahv_menu_update(AhvMenu *m, AhvMenuEvent event, uint64_t now)
{
    if (!m || !m->entries || event > AHV_MENU_INTERACT || event < AHV_MENU_TICK) return 0;
    if (m->committed) return m->choice;
    if (now < m->last_ms) m->paused = 1;
    else m->last_ms = now;
    if (event != AHV_MENU_TICK) m->paused = 1;
    if (event == AHV_MENU_UP || event == AHV_MENU_DOWN) {
        for (size_t n = 0, i = m->selected; n < m->count; ++n) {
            i = event == AHV_MENU_UP ? (i + m->count - 1) % m->count : (i + 1) % m->count;
            if (m->entries[i].ready) { m->selected = i; break; }
        }
    }
    if (event == AHV_MENU_RECOVERY) m->selected = m->recovery;
    if (event == AHV_MENU_CONFIRM || event == AHV_MENU_RECOVERY ||
        (!m->paused && m->last_ms - m->started_ms >= AHV_MENU_COUNTDOWN_MS)) {
        m->choice = m->entries[m->selected].id;
        m->committed = 1;
    }
    return m->choice;
}
