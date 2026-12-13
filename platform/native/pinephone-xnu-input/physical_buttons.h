/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PHYSICAL_BUTTONS_H
#define APPLEHV_PHYSICAL_BUTTONS_H

#include "buttons.h"
#include <stdint.h>

enum {
    AHV_PEK_RISE = 0x40,
    AHV_PEK_FALL = 0x20,
    AHV_PEK_SHORT = 0x10,
    AHV_PEK_LONG = 0x08,
    AHV_LRADC_KEYUP = 0x10,
    AHV_LRADC_KEYDOWN = 0x02,
};

typedef struct {
    AhvButtons logical;
    uint32_t physical_mask;
    uint32_t injected_mask;
} AhvPhysicalButtons;

typedef int (*AhvChordDispatch)(void *context, uint32_t page,
                                uint32_t usage, int pressed);
typedef enum {
    AHV_SCREENSHOT_HOME_RINGER = 0,
    AHV_SCREENSHOT_HOME_POWER = 1
} AhvScreenshotMode;
typedef struct {
    unsigned phase;
    AhvScreenshotMode mode;
} AhvScreenshotChord;

/* Repeated requests while active coalesce. Call tick with spaced polls.
 * Restore ringer only after Home is released, avoiding a second capture. */
void ahv_screenshot_chord_request(AhvScreenshotChord *chord,
                                   AhvScreenshotMode mode);
int ahv_screenshot_chord_tick(AhvScreenshotChord *chord, int home_down,
                              int power_down,
                              AhvChordDispatch dispatch, void *context);
/* While a synthetic key is held, defer physical transitions to the release
 * phase. tick restores the physical state without duplicate presses. */
int ahv_screenshot_chord_holds(const AhvScreenshotChord *, AhvButton);

AhvButtonsResult ahv_physical_buttons_init(AhvPhysicalButtons *state,
                                           AhvButtonDispatch dispatch,
                                           void *context);
AhvButtonsResult ahv_physical_buttons_pek(AhvPhysicalButtons *state,
                                          uint8_t status);
AhvButtonsResult ahv_physical_buttons_lradc(AhvPhysicalButtons *state,
                                            uint32_t status, uint32_t data);
AhvButtonsResult ahv_physical_buttons_inject(AhvPhysicalButtons *state,
                                             uint32_t source_mask);

#endif
