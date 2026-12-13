/* SPDX-License-Identifier: MIT */
#include "physical_buttons.h"

void ahv_screenshot_chord_request(AhvScreenshotChord *chord,
                                   AhvScreenshotMode mode)
{
    if (chord && !chord->phase &&
        (mode == AHV_SCREENSHOT_HOME_RINGER || mode == AHV_SCREENSHOT_HOME_POWER)) {
        chord->mode = mode;
        chord->phase = 1;
    }
}

int ahv_screenshot_chord_holds(const AhvScreenshotChord *chord, AhvButton button)
{
    if (!chord || chord->mode != AHV_SCREENSHOT_HOME_POWER) return 0;
    return (button == AHV_BUTTON_HOME &&
            (chord->phase == 2 || chord->phase == 3)) ||
           (button == AHV_BUTTON_POWER &&
            (chord->phase == 3 || chord->phase == 4));
}

int ahv_screenshot_chord_tick(AhvScreenshotChord *chord, int home_down,
                              int power_down,
                              AhvChordDispatch dispatch, void *context)
{
    if (!chord || !dispatch || chord->phase > 4 ||
        (chord->mode != AHV_SCREENSHOT_HOME_RINGER &&
         chord->mode != AHV_SCREENSHOT_HOME_POWER)) return 0;
    unsigned phase = chord->phase;
    if (chord->mode == AHV_SCREENSHOT_HOME_POWER) {
        if (!phase) return 1;
        int home = phase == 1 || phase == 3;
        int held = home ? home_down : power_down;
        /* Stock 7E18 triggers on release while the other key's timer is
         * active. A held physical key already supplies the press; it must
         * never receive a synthetic release or a duplicate down event. */
        if (!held && !dispatch(context, 0x0c, home ? 0x40u : 0x30u, phase <= 2))
            return 0;
        chord->phase = phase == 4 ? 0 : phase + 1;
        return 1;
    }
    if (!phase || (phase == 4 && home_down)) return 1;
    uint32_t page = phase == 1 || phase == 3 ? 0x0cu : 0x0bu;
    uint32_t usage = page == 0x0cu ? 0x40u : 0x2eu;
    int pressed = phase == 1 || phase == 2 || (phase == 3 && home_down);
    if (!dispatch(context, page, usage, pressed)) return 0;
    chord->phase = phase == 4 ? 0 : phase + 1;
    return 1;
}

static AhvButtonsResult deliver(AhvPhysicalButtons *state)
{
    return ahv_buttons_update(&state->logical,
                              state->physical_mask | state->injected_mask);
}

AhvButtonsResult ahv_physical_buttons_init(AhvPhysicalButtons *state,
                                           AhvButtonDispatch dispatch,
                                           void *context)
{
    if (!state) {
        return AHV_BUTTONS_INVALID;
    }
    const AhvButton mapping[3] = {
        AHV_BUTTON_POWER, AHV_BUTTON_HOME, AHV_BUTTON_SCREENSHOT
    };
    state->physical_mask = 0;
    state->injected_mask = 0;
    return ahv_buttons_init(&state->logical, mapping, dispatch, context);
}

AhvButtonsResult ahv_physical_buttons_pek(AhvPhysicalButtons *state,
                                          uint8_t status)
{
    if (!state) {
        return AHV_BUTTONS_INVALID;
    }
    AhvButtonsResult result;
    /* The PMIC latches both edges. Preserve a tap shorter than one poll. */
    if (status & AHV_PEK_FALL) {
        state->physical_mask |= 1u;
        result = deliver(state);
        if (result != AHV_BUTTONS_OK) {
            return result;
        }
    }
    if (status & AHV_PEK_RISE) {
        state->physical_mask &= ~1u;
        result = deliver(state);
        if (result != AHV_BUTTONS_OK) {
            return result;
        }
    }
    if ((status & AHV_PEK_SHORT) &&
        !(status & (AHV_PEK_FALL | AHV_PEK_RISE))) {
        state->physical_mask |= 1u;
        result = deliver(state);
        if (result != AHV_BUTTONS_OK) {
            return result;
        }
        state->physical_mask &= ~1u;
        return deliver(state);
    }
    /* The long-press status never becomes a synthetic hold. The PMIC may
     * independently power off the board; tests use only brief taps. */
    return AHV_BUTTONS_OK;
}

AhvButtonsResult ahv_physical_buttons_lradc(AhvPhysicalButtons *state,
                                            uint32_t status, uint32_t data)
{
    if (!state || (data & ~0x3fu)) {
        return AHV_BUTTONS_INVALID;
    }
    AhvButtonsResult result;
    if (status & AHV_LRADC_KEYDOWN) {
        /* The live Jumpdrive DT declares 200 and 400 mV on channel 0,
         * supplied by ALDO3 at 3 V. With the A64 2/3 Vref divider the
         * expected 6-bit codes are about 6 and 13. The midpoint separates
         * the two, and high codes are
         * no key. An unclassified sample cannot create a Home press. */
        uint32_t source = data >= 3 && data <= 9 ? 2u :
                          data >= 10 && data <= 17 ? 4u : 0u;
        state->physical_mask = (state->physical_mask & ~6u) | source;
        result = deliver(state);
        if (result != AHV_BUTTONS_OK) {
            return result;
        }
    }
    if (status & AHV_LRADC_KEYUP) {
        state->physical_mask &= ~6u;
        return deliver(state);
    }
    return AHV_BUTTONS_OK;
}

AhvButtonsResult ahv_physical_buttons_inject(AhvPhysicalButtons *state,
                                             uint32_t source_mask)
{
    if (!state || (source_mask & ~7u)) {
        return AHV_BUTTONS_INVALID;
    }
    state->injected_mask = source_mask;
    return deliver(state);
}
