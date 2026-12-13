/* SPDX-License-Identifier: MIT */
#include "service.h"

#include "buttons.h"
#include "hid.h"

#include <stddef.h>

enum { AHV_INPUT_BRIDGE_MASK = 7u };

static AhvButtons buttons;
static AhvHidButtonSink sink;
static volatile const uint32_t *bridge;
static void *button_service;
static void *button_timer;
static uint32_t last_sequence;
static int sequence_known;
static int buttons_initialized;

static const AhvInputServiceBindings *bindings(void)
{
    return &ahv_input_service_bindings;
}

static int bindings_complete(void)
{
    const AhvInputServiceBindings *b = bindings();
    return b->original_start && b->map_bridge && b->timer_create &&
           b->get_work_loop && b->work_loop_add_event_source &&
           b->work_loop_remove_event_source && b->event_source_enable &&
           b->timer_arm && b->timer_cancel && b->release_object &&
           b->timestamp && b->dispatch_keyboard_event && b->log &&
           b->bridge_physical_address && b->poll_interval_us;
}

void native_input_shutdown(void)
{
    const AhvInputServiceBindings *b = bindings();
    if (!button_service) {
        return;
    }
    if (button_timer) {
        b->timer_cancel(b->context, button_timer);
        void *loop = b->get_work_loop(b->context, button_service);
        if (loop) {
            (void)b->work_loop_remove_event_source(b->context, loop,
                                                  button_timer);
        }
    }
    if (buttons_initialized) {
        AhvButtonsResult result = ahv_buttons_release_all(&buttons);
        if (result != AHV_BUTTONS_OK) {
            b->log(b->context, "AppleHV input key release failed", result);
        }
        buttons_initialized = 0;
    }
    if (button_timer) {
        b->release_object(b->context, button_timer);
    }
    button_timer = NULL;
    button_service = NULL;
    bridge = NULL;
    sequence_known = 0;
    last_sequence = 0;
}

int native_input_start(void *self, void *provider)
{
    const AhvInputServiceBindings *b = bindings();
    const AhvButton mapping[3] = {
        AHV_BUTTON_POWER, AHV_BUTTON_HOME, AHV_BUTTON_NONE
    };
    if (!self || !bindings_complete() || button_service) {
        return 0;
    }
    volatile const uint32_t *mapped = b->map_bridge(
        b->context, b->bridge_physical_address, 0x1000);
    if (!mapped || !b->original_start(self, provider)) {
        return 0;
    }
    bridge = mapped;
    button_service = self;
    sink = (AhvHidButtonSink){
        b->context, self, AHV_HID_N45, b->timestamp,
        b->dispatch_keyboard_event
    };
    if (ahv_buttons_init(&buttons, mapping, ahv_hid_button_dispatch,
                         &sink) != AHV_BUTTONS_OK) {
        native_input_shutdown();
        return 0;
    }
    buttons_initialized = 1;
    button_timer = b->timer_create(b->context, self, native_input_tick);
    void *loop = b->get_work_loop(b->context, self);
    if (!button_timer || !loop ||
        b->work_loop_add_event_source(b->context, loop, button_timer) != 0) {
        native_input_shutdown();
        return 0;
    }
    b->event_source_enable(b->context, button_timer);
    if (b->timer_arm(b->context, button_timer, b->poll_interval_us) != 0) {
        native_input_shutdown();
        return 0;
    }
    b->log(b->context, "AppleHV input bridge started", 0);
    return 1;
}

void native_input_tick(void *target, void *source)
{
    const AhvInputServiceBindings *b = bindings();
    if (target != button_service || !bridge || !button_timer ||
        source != button_timer) {
        return;
    }
    uint32_t sequence = 0;
    uint32_t mask = 0;
    int stable = 0;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        uint32_t before = bridge[1];
        mask = bridge[0];
        sequence = bridge[1];
        if (before == sequence) {
            stable = 1;
            break;
        }
    }
    if (!stable || (mask & ~AHV_INPUT_BRIDGE_MASK)) {
        b->log(b->context, "AppleHV input bridge invalid snapshot", mask);
    } else {
        if (sequence_known && sequence - last_sequence > 1u) {
            b->log(b->context, "AppleHV input bridge missed edges",
                   sequence - last_sequence);
        }
        AhvButtonsResult result = ahv_buttons_update(&buttons, mask);
        if (result == AHV_BUTTONS_OK) {
            last_sequence = sequence;
            sequence_known = 1;
        } else {
            b->log(b->context, "AppleHV input dispatch failed", result);
        }
    }
    if (b->timer_arm(b->context, button_timer, b->poll_interval_us) != 0) {
        b->log(b->context, "AppleHV input timer rearm failed", 0);
        native_input_shutdown();
    }
}
