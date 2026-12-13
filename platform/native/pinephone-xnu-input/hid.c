/* SPDX-License-Identifier: MIT */
#include "hid.h"

int ahv_hid_button_dispatch(void *context, AhvButton button, int pressed)
{
    AhvHidButtonSink *sink = context;
    uint32_t usage;
    uint32_t high;
    uint32_t low;

    if (!sink || !sink->service || !sink->timestamp ||
        !sink->dispatch_keyboard_event ||
        (sink->profile != AHV_HID_N45 && sink->profile != AHV_HID_M68) ||
        (pressed != 0 && pressed != 1)) {
        return 0;
    }
    switch (button) {
    case AHV_BUTTON_POWER:
        usage = 0x30;
        break;
    case AHV_BUTTON_HOME:
        usage = 0x40;
        break;
    case AHV_BUTTON_VOLUME_UP:
        if (sink->profile != AHV_HID_M68) {
            return 0;
        }
        usage = 0xe9;
        break;
    case AHV_BUTTON_VOLUME_DOWN:
        if (sink->profile != AHV_HID_M68) {
            return 0;
        }
        usage = 0xea;
        break;
    default:
        return 0;
    }
    if (!sink->timestamp(sink->context, &high, &low)) {
        return 0;
    }
    return sink->dispatch_keyboard_event(sink->context, sink->service,
                                         high, low, 0x0c, usage,
                                         (uint32_t)pressed, 0);
}
