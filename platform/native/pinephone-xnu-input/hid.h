/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_NATIVE_BUTTON_HID_H
#define APPLEHV_NATIVE_BUTTON_HID_H

#include "buttons.h"

typedef enum {
    AHV_HID_N45,
    AHV_HID_M68
} AhvHidProfile;

/* The integrator binds these to the original XNU clock and HID service. */
typedef struct {
    void *context;
    void *service;
    AhvHidProfile profile;
    int (*timestamp)(void *context, uint32_t *high, uint32_t *low);
    int (*dispatch_keyboard_event)(void *context, void *service,
                                   uint32_t time_high, uint32_t time_low,
                                   uint32_t usage_page, uint32_t usage,
                                   uint32_t pressed, uint32_t options);
} AhvHidButtonSink;

/* AhvButtonDispatch implementation for ahv_buttons_init. A failed call keeps
 * the edge pending in AhvButtons; an unsupported N45 volume key is rejected.
 */
int ahv_hid_button_dispatch(void *context, AhvButton button, int pressed);

#endif
