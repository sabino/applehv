#include "buttons.h"
#include "hid.h"

#include <assert.h>
#include <stdio.h>

typedef struct {
    unsigned calls;
    uint32_t page[8];
    uint32_t usage[8];
    uint32_t down[8];
    unsigned fail_clock;
    unsigned fail_send;
} Log;

static int timestamp(void *context, uint32_t *high, uint32_t *low)
{
    Log *log = context;
    if (log->fail_clock) {
        return 0;
    }
    *high = 0x1234;
    *low = 0x5678;
    return 1;
}

static int send_event(void *context, void *service,
                      uint32_t high, uint32_t low, uint32_t page,
                      uint32_t usage, uint32_t down, uint32_t options)
{
    Log *log = context;
    assert(service == log);
    assert(high == 0x1234 && low == 0x5678 && options == 0);
    if (log->fail_send) {
        return 0;
    }
    assert(log->calls < 8);
    log->page[log->calls] = page;
    log->usage[log->calls] = usage;
    log->down[log->calls] = down;
    log->calls++;
    return 1;
}

int main(void)
{
    Log log = {0};
    AhvHidButtonSink sink = {&log, &log, AHV_HID_N45, timestamp, send_event};
    AhvButtons buttons;
    const AhvButton mapping[3] = {
        AHV_BUTTON_POWER, AHV_BUTTON_HOME, AHV_BUTTON_NONE
    };

    assert(ahv_buttons_init(&buttons, mapping, ahv_hid_button_dispatch,
                            &sink) == AHV_BUTTONS_OK);
    log.fail_clock = 1;
    assert(ahv_buttons_update(&buttons, AHV_BUTTON_SOURCE_POWER) ==
           AHV_BUTTONS_DISPATCH_FAILED);
    assert(log.calls == 0 && buttons.delivered == 0);
    log.fail_clock = 0;
    assert(ahv_buttons_update(&buttons, AHV_BUTTON_SOURCE_POWER) ==
           AHV_BUTTONS_OK);
    assert(ahv_buttons_update(&buttons, AHV_BUTTON_SOURCE_POWER |
                             AHV_BUTTON_SOURCE_VOLUME_UP) == AHV_BUTTONS_OK);
    assert(ahv_buttons_release_all(&buttons) == AHV_BUTTONS_OK);
    assert(log.calls == 4);
    assert(log.page[0] == 0x0c && log.usage[0] == 0x30 && log.down[0] == 1);
    assert(log.usage[1] == 0x40 && log.down[1] == 1);
    assert(log.usage[2] == 0x30 && log.down[2] == 0);
    assert(log.usage[3] == 0x40 && log.down[3] == 0);

    sink.profile = AHV_HID_M68;
    log.fail_send = 1;
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_VOLUME_UP, 1) == 0);
    log.fail_send = 0;
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_VOLUME_UP, 1));
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_VOLUME_DOWN, 0));
    assert(log.usage[4] == 0xe9 && log.usage[5] == 0xea);
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_NONE, 1) == 0);
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_HOME, 2) == 0);
    sink.profile = AHV_HID_N45;
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_VOLUME_UP, 1) == 0);
    sink.service = NULL;
    assert(ahv_hid_button_dispatch(&sink, AHV_BUTTON_POWER, 1) == 0);
    puts("native_button_hid_test: PASS");
    return 0;
}
