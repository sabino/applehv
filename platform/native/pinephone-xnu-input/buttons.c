/* SPDX-License-Identifier: MIT */
#include "buttons.h"

static int valid_mapping(const AhvButton mapping[3])
{
    if (!mapping) {
        return 0;
    }
    for (unsigned i = 0; i < 3; ++i) {
        if ((unsigned)mapping[i] >= AHV_BUTTON_COUNT) {
            return 0;
        }
    }
    return 1;
}

AhvButtonsResult ahv_buttons_init(AhvButtons *state,
                                  const AhvButton mapping[3],
                                  AhvButtonDispatch dispatch, void *context)
{
    if (!state || !dispatch || !valid_mapping(mapping)) {
        return AHV_BUTTONS_INVALID;
    }
    state->delivered = 0;
    state->dispatch = dispatch;
    state->context = context;
    for (unsigned i = 0; i < 3; ++i) {
        state->mapping[i] = mapping[i];
    }
    return AHV_BUTTONS_OK;
}

AhvButtonsResult ahv_buttons_configure(AhvButtons *state,
                                       const AhvButton mapping[3])
{
    if (!state || !state->dispatch || !valid_mapping(mapping)) {
        return AHV_BUTTONS_INVALID;
    }
    if (state->delivered) {
        return AHV_BUTTONS_HELD;
    }
    for (unsigned i = 0; i < 3; ++i) {
        state->mapping[i] = mapping[i];
    }
    return AHV_BUTTONS_OK;
}

AhvButtonsResult ahv_buttons_update(AhvButtons *state, uint32_t source_mask)
{
    if (!state || !state->dispatch || !valid_mapping(state->mapping) ||
        (source_mask & ~AHV_BUTTON_SOURCE_MASK)) {
        return AHV_BUTTONS_INVALID;
    }
    uint32_t desired = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if ((source_mask & (1u << i)) && state->mapping[i] != AHV_BUTTON_NONE) {
            desired |= 1u << state->mapping[i];
        }
    }
    /* Release before pressing. Aliased physical sources share one logical
     * level, and a failed sink call leaves only that edge pending for retry. */
    for (unsigned pressed = 0; pressed < 2; ++pressed) {
        for (unsigned button = 1; button < AHV_BUTTON_COUNT; ++button) {
            uint32_t bit = 1u << button;
            int was_down = !!(state->delivered & bit);
            int is_down = !!(desired & bit);
            if (was_down == is_down || is_down != (int)pressed) {
                continue;
            }
            if (!state->dispatch(state->context, (AhvButton)button, is_down)) {
                return AHV_BUTTONS_DISPATCH_FAILED;
            }
            if (is_down) {
                state->delivered |= bit;
            } else {
                state->delivered &= ~bit;
            }
        }
    }
    return AHV_BUTTONS_OK;
}

AhvButtonsResult ahv_buttons_release_all(AhvButtons *state)
{
    return ahv_buttons_update(state, 0);
}
