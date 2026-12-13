/* SPDX-License-Identifier: MIT */
#include "physical_buttons.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    AhvButton button[32];
    int pressed[32];
    unsigned count;
    uint32_t page[32], usage[32];
    int fail;
} Events;

static int capture(void *context, AhvButton button, int pressed)
{
    Events *e = context;
    assert(e->count < 32);
    e->button[e->count] = button;
    e->pressed[e->count++] = pressed;
    return 1;
}

static int hid(void *context, uint32_t page, uint32_t usage, int pressed)
{
    Events *e = context;
    if (e->fail) return 0;
    assert(e->count < 32);
    e->page[e->count] = page; e->usage[e->count] = usage;
    e->pressed[e->count++] = pressed;
    return 1;
}

int main(void)
{
    AhvPhysicalButtons state;
    Events e = {0};
    assert(ahv_physical_buttons_init(&state, capture, &e) == AHV_BUTTONS_OK);
    assert(ahv_physical_buttons_pek(&state, AHV_PEK_FALL | AHV_PEK_RISE |
                                   AHV_PEK_SHORT) == AHV_BUTTONS_OK);
    assert(e.count == 2 && e.button[0] == AHV_BUTTON_POWER &&
           e.pressed[0] && !e.pressed[1]);
    assert(ahv_physical_buttons_pek(&state, AHV_PEK_SHORT) == AHV_BUTTONS_OK);
    assert(e.count == 4 && e.pressed[2] && !e.pressed[3]);
    assert(ahv_physical_buttons_pek(&state, AHV_PEK_LONG) == AHV_BUTTONS_OK);
    assert(e.count == 4);
    assert(ahv_physical_buttons_lradc(&state, AHV_LRADC_KEYDOWN, 6) == AHV_BUTTONS_OK);
    assert(e.count == 5 && e.button[4] == AHV_BUTTON_HOME && e.pressed[4]);
    assert(ahv_physical_buttons_lradc(&state, AHV_LRADC_KEYDOWN, 12) == AHV_BUTTONS_OK);
    assert(e.count == 7 && e.button[5] == AHV_BUTTON_HOME && !e.pressed[5] &&
           e.button[6] == AHV_BUTTON_SCREENSHOT && e.pressed[6]);
    assert(ahv_physical_buttons_lradc(&state, AHV_LRADC_KEYUP, 12) == AHV_BUTTONS_OK);
    assert(e.count == 8 && !e.pressed[7]);
    assert(ahv_physical_buttons_lradc(&state,
           AHV_LRADC_KEYDOWN | AHV_LRADC_KEYUP, 12) == AHV_BUTTONS_OK);
    assert(e.count == 10 && e.pressed[8] && !e.pressed[9]);
    assert(ahv_physical_buttons_lradc(&state, AHV_LRADC_KEYDOWN, 63) ==
           AHV_BUTTONS_OK && e.count == 10);
    assert(ahv_physical_buttons_inject(&state, 1) == AHV_BUTTONS_OK);
    assert(ahv_physical_buttons_inject(&state, 0) == AHV_BUTTONS_OK);
    assert(e.count == 12 && e.button[10] == AHV_BUTTON_POWER &&
           e.pressed[10] && !e.pressed[11]);
    assert(ahv_physical_buttons_inject(&state, 8) == AHV_BUTTONS_INVALID);

    AhvScreenshotChord chord = {0};
    e = (Events){0};
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e) && e.count == 0);
    ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_RINGER);
    e.fail = 1;
    assert(!ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e) && chord.phase == 1);
    e.fail = 0;
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_RINGER); /* held/repeated request coalesces */
    assert(chord.phase == 2);
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(chord.phase == 0 && e.count == 4);
    assert(e.page[0] == 0x0c && e.usage[0] == 0x40 && e.pressed[0]);
    assert(e.page[1] == 0x0b && e.usage[1] == 0x2e && e.pressed[1]);
    assert(e.page[2] == 0x0c && e.usage[2] == 0x40 && !e.pressed[2]);
    assert(e.page[3] == 0x0b && e.usage[3] == 0x2e && !e.pressed[3]);
    ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_RINGER);
    for (int i = 0; i < 3; ++i) assert(ahv_screenshot_chord_tick(&chord, 1, 0, hid, &e));
    assert(e.pressed[6]); /* preserve physical Home */
    assert(ahv_screenshot_chord_tick(&chord, 1, 0, hid, &e) && e.count == 7);
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e) && e.count == 8);
    assert(!ahv_screenshot_chord_tick(NULL, 0, 0, hid, &e));

    /* 7E18: one brief Home+Power chord, with retries at every edge. */
    chord = (AhvScreenshotChord){0}; e = (Events){0};
    ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_POWER);
    for (unsigned phase = 1; phase <= 4; ++phase) {
        e.fail = 1;
        assert(!ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
        assert(chord.phase == phase && e.count == phase - 1);
        e.fail = 0;
        assert(ahv_screenshot_chord_holds(&chord, AHV_BUTTON_HOME) ==
               (phase == 2 || phase == 3));
        assert(ahv_screenshot_chord_holds(&chord, AHV_BUTTON_POWER) ==
               (phase == 3 || phase == 4));
        ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_RINGER);
        assert(chord.mode == AHV_SCREENSHOT_HOME_POWER); /* coalesce, don't switch */
        assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    }
    assert(!chord.phase && e.count == 4);
    for (unsigned i = 0; i < 4; ++i) {
        assert(e.page[i] == 0x0c && e.usage[i] == (i % 2 ? 0x30u : 0x40u));
        assert(e.pressed[i] == (i < 2));
    }
    /* A physically held key supplies its own edges; the shortcut may neither
     * repeat its down nor release it. The other key still makes a full tap. */
    for (unsigned held = 1; held <= 3; ++held) {
        chord = (AhvScreenshotChord){0}; e = (Events){0};
        ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_POWER);
        for (unsigned i = 0; i < 4; ++i)
            assert(ahv_screenshot_chord_tick(&chord, held & 1, held & 2, hid, &e));
        assert(!chord.phase && e.count == (held == 3 ? 0u : 2u));
        if (held != 3) {
            assert(e.usage[0] == (held == 1 ? 0x30u : 0x40u));
            assert(e.usage[1] == e.usage[0] && e.pressed[0] && !e.pressed[1]);
        }
    }
    /* A physical release deferred while the chord owns Home is delivered
     * by phase 3, and ownership does not end if that HID edge fails. */
    chord = (AhvScreenshotChord){0}; e = (Events){0};
    ahv_screenshot_chord_request(&chord, AHV_SCREENSHOT_HOME_POWER);
    assert(ahv_screenshot_chord_tick(&chord, 1, 0, hid, &e));
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    e.fail = 1;
    assert(!ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(ahv_screenshot_chord_holds(&chord, AHV_BUTTON_HOME));
    e.fail = 0;
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(ahv_screenshot_chord_tick(&chord, 0, 0, hid, &e));
    assert(e.count == 3 && e.usage[1] == 0x40 && !e.pressed[1]);
    ahv_screenshot_chord_request(&chord, (AhvScreenshotMode)2);
    assert(!chord.phase);
    puts("physical_buttons_test: PASS");
    return 0;
}
