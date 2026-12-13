/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include "buttons.h"

typedef struct {
    AhvButton button[32];
    int down[32];
    unsigned count;
    unsigned attempts;
    unsigned fail_attempt;
} Sink;

static int dispatch(void *context, AhvButton button, int down)
{
    Sink *sink = context;
    if (++sink->attempts == sink->fail_attempt) {
        return 0;
    }
    assert(sink->count < 32);
    sink->button[sink->count] = button;
    sink->down[sink->count++] = down;
    return 1;
}

int main(void)
{
    const AhvButton temporary_home[3] = {
        AHV_BUTTON_POWER, AHV_BUTTON_HOME, AHV_BUTTON_VOLUME_DOWN
    };
    const AhvButton alias[3] = {
        AHV_BUTTON_POWER, AHV_BUTTON_HOME, AHV_BUTTON_HOME
    };
    AhvButton invalid[3] = {AHV_BUTTON_POWER, AHV_BUTTON_COUNT, AHV_BUTTON_NONE};
    AhvButtons state;
    Sink sink = {0};
    assert(ahv_buttons_init(&state, temporary_home, dispatch, &sink) == AHV_BUTTONS_OK);
    assert(ahv_buttons_update(&state, 2) == AHV_BUTTONS_OK);
    assert(sink.count == 1 && sink.button[0] == AHV_BUTTON_HOME && sink.down[0]);
    assert(ahv_buttons_update(&state, 2) == AHV_BUTTONS_OK && sink.count == 1);
    assert(ahv_buttons_configure(&state, alias) == AHV_BUTTONS_HELD);
    assert(ahv_buttons_release_all(&state) == AHV_BUTTONS_OK);
    assert(sink.count == 2 && !sink.down[1]);
    assert(ahv_buttons_configure(&state, alias) == AHV_BUTTONS_OK);
    assert(ahv_buttons_update(&state, 6) == AHV_BUTTONS_OK && sink.count == 3);
    assert(ahv_buttons_update(&state, 4) == AHV_BUTTONS_OK && sink.count == 3);
    assert(ahv_buttons_release_all(&state) == AHV_BUTTONS_OK && sink.count == 4);
    assert(ahv_buttons_configure(&state, temporary_home) == AHV_BUTTONS_OK);
    sink.fail_attempt = sink.attempts + 2;
    assert(ahv_buttons_update(&state, 3) == AHV_BUTTONS_DISPATCH_FAILED);
    assert(sink.count == 5 && sink.button[4] == AHV_BUTTON_POWER && sink.down[4]);
    assert(ahv_buttons_update(&state, 3) == AHV_BUTTONS_OK);
    assert(sink.count == 6 && sink.button[5] == AHV_BUTTON_HOME && sink.down[5]);
    assert(ahv_buttons_update(&state, 4) == AHV_BUTTONS_OK);
    assert(sink.count == 9 && !sink.down[6] && !sink.down[7] && sink.down[8]);
    assert(sink.button[8] == AHV_BUTTON_VOLUME_DOWN);
    assert(ahv_buttons_update(&state, 8) == AHV_BUTTONS_INVALID && sink.count == 9);
    assert(ahv_buttons_release_all(&state) == AHV_BUTTONS_OK);
    assert(ahv_buttons_configure(&state, invalid) == AHV_BUTTONS_INVALID);
    assert(ahv_buttons_init(0, temporary_home, dispatch, &sink) == AHV_BUTTONS_INVALID);
    assert(ahv_buttons_init(&state, 0, dispatch, &sink) == AHV_BUTTONS_INVALID);
    assert(ahv_buttons_init(&state, temporary_home, 0, &sink) == AHV_BUTTONS_INVALID);
    puts("native_buttons_test: PASS");
    return 0;
}
