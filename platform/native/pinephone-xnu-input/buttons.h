/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_NATIVE_BUTTONS_H
#define APPLEHV_NATIVE_BUTTONS_H

#include <stdint.h>

/* Source identities, independent of GPIO, ADC, PMIC or the QEMU test bridge. */
enum {
    AHV_BUTTON_SOURCE_POWER = 1u,
    AHV_BUTTON_SOURCE_VOLUME_UP = 2u,
    AHV_BUTTON_SOURCE_VOLUME_DOWN = 4u,
    AHV_BUTTON_SOURCE_MASK = 7u
};

typedef enum {
    AHV_BUTTON_NONE,
    AHV_BUTTON_POWER,
    AHV_BUTTON_HOME,
    AHV_BUTTON_VOLUME_UP,
    AHV_BUTTON_VOLUME_DOWN,
    AHV_BUTTON_SCREENSHOT,
    AHV_BUTTON_COUNT
} AhvButton;

typedef enum {
    AHV_BUTTONS_OK,
    AHV_BUTTONS_INVALID,
    AHV_BUTTONS_DISPATCH_FAILED,
    AHV_BUTTONS_HELD
} AhvButtonsResult;

/* Return nonzero only when this edge has been accepted by the event sink. */
typedef int (*AhvButtonDispatch)(void *context, AhvButton button, int pressed);

typedef struct {
    AhvButton mapping[3];
    uint32_t delivered;
    AhvButtonDispatch dispatch;
    void *context;
} AhvButtons;

AhvButtonsResult ahv_buttons_init(AhvButtons *state,
                                  const AhvButton mapping[3],
                                  AhvButtonDispatch dispatch, void *context);
/* Remapping held buttons is rejected. Release them explicitly first. */
AhvButtonsResult ahv_buttons_configure(AhvButtons *state,
                                       const AhvButton mapping[3]);
/* Full source-state snapshots; repeats generate no duplicate edges. */
AhvButtonsResult ahv_buttons_update(AhvButtons *state, uint32_t source_mask);
AhvButtonsResult ahv_buttons_release_all(AhvButtons *state);

#endif
