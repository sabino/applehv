/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#include "../platform/native/pinephone-xnu-display/backlight.h"

int main(void)
{
    uint32_t gate = 8u;
    uint32_t reset = 8u;
    uint32_t control = 0x100u;
    uint32_t period = 0u;
    uint32_t pl_cfg1 = 0x77777777u;
    uint32_t ph_cfg1 = 0x77777777u;
    uint32_t ph_data = 0u;
    AhvPinePhoneBacklightRegisters r = {
        &gate, &reset, &control, &period, &pl_cfg1, &ph_cfg1, &ph_data
    };

    assert(ahv_pinephone_backlight_set(&r, 500u) == 0);
    assert(period == (1199u << 16) + 599u);
    assert(control == 0x15fu);
    assert(gate == 9u && reset == 9u);
    assert(pl_cfg1 == ((0x77777777u & ~(15u << 8)) | (2u << 8)));
    assert(ph_cfg1 == ((0x77777777u & ~(15u << 8)) | (1u << 8)));
    assert((ph_data & (1u << 10)) != 0);

    assert(ahv_pinephone_backlight_set(&r, 0u) == 0);
    assert(period == 1199u << 16);
    assert((control & ((1u << 6) | (1u << 4))) == 0);
    assert((ph_data & (1u << 10)) == 0);

    assert(ahv_pinephone_backlight_set(&r, 1000u) == 0);
    assert((period & 0xffffu) == 1199u);
    assert((ph_data & (1u << 10)) != 0);
    uint32_t saved = period;
    assert(ahv_pinephone_backlight_set(&r, 1001u) == -1);
    assert(period == saved);
    assert(ahv_pinephone_backlight_set(0, 500u) == -1);
    puts("native_backlight_test: PASS");
    return 0;
}
