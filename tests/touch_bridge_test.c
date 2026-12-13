/* SPDX-License-Identifier: MIT */
#include "touch_bridge.h"

#include <assert.h>

int main(void)
{
    assert(ahv_touch_uptime_ms(23999u) == 0);
    assert(ahv_touch_uptime_ms(24000u) == 1);
    assert(ahv_touch_uptime_ms(24000000ull * 720u) == 720000u);
    assert(ahv_touch_uptime_ms(24000ull * (0x100000000ull + 7u)) == 7);
    AhvTouchBridge bridge = {0};
    AhvGoodixFrame frame = {0};
    uint8_t body[AHV_MT44_MAX_BYTES];
    size_t length = 0;
    frame.count = 1;
    frame.contacts[0] = (AhvGoodixContact){.id = 3, .x = 100,
                                            .y = 900, .size = 20};
    assert(ahv_touch_bridge_update(&bridge, &frame, 10, body,
                                   sizeof(body), &length));
    assert(length == 52 && body[0] == 0x44 && body[25] == 3 &&
           body[24] == 4 && bridge.active_mask == (1u << 3));
    frame.contacts[0].x = 150;
    frame.contacts[0].y = 920;
    assert(ahv_touch_bridge_update(&bridge, &frame, 50, body,
                                   sizeof(body), &length));
    assert(body[25] == 4);
    assert((int16_t)(body[32] | (body[33] << 8)) == 9025);
    assert((int16_t)(body[34] | (body[35] << 8)) == -3800);
    frame.count = 0;
    assert(ahv_touch_bridge_update(&bridge, &frame, 90, body,
                                   sizeof(body), &length));
    assert(body[25] == 7 && bridge.active_mask == 0 &&
           bridge.needs_full_end);
    assert(body[32] == 0 && body[33] == 0 &&
           body[34] == 0 && body[35] == 0);
    assert(ahv_touch_bridge_full_end(&bridge, 130, body,
                                     sizeof(body), &length));
    assert(body[25] == 0 && !bridge.needs_full_end);
    assert(!ahv_touch_bridge_full_end(&bridge, 170, body,
                                      sizeof(body), &length));
    /* Measured 60-70 ms intervals must reduce velocity relative to the old
     * assumed 40 ms poll, with the same mapped displacement. */
    for (uint32_t dt = 60; dt <= 70; dt += 10) {
        AhvTouchBridge measured = {0};
        frame.count = 1;
        frame.contacts[0].x = 100;
        frame.contacts[0].y = 900;
        uint32_t start = ahv_touch_uptime_ms(24000000ull * 600u);
        assert(ahv_touch_bridge_update(&measured, &frame, start, body,
                                       sizeof(body), &length));
        frame.contacts[0].x = 150;
        frame.contacts[0].y = 920;
        uint32_t end = ahv_touch_uptime_ms(24000ull * (600000u + dt));
        assert(ahv_touch_bridge_update(&measured, &frame, end, body,
                                       sizeof(body), &length));
        assert((int16_t)(body[32] | (body[33] << 8)) == 361000 / (int32_t)dt);
        assert((int16_t)(body[34] | (body[35] << 8)) == -152000 / (int32_t)dt);
    }
    frame.count = 1;
    frame.contacts[0].x = 10; /* outside centered guest viewport */
    assert(!ahv_touch_bridge_update(&bridge, &frame, 180, body,
                                    sizeof(body), &length));
    assert(bridge.active_mask == 0);

    /* Raw tracking IDs and ordering do not identify fingers in the original
     * HID child-event table. Distinct stable slots must survive reordering
     * and one finger lifting while the other remains down. */
    AhvTouchBridge pinch = {0};
    frame.count = 2;
    frame.contacts[0] = (AhvGoodixContact){.id = 3, .x = 250,
                                            .y = 700, .size = 20};
    frame.contacts[1] = (AhvGoodixContact){.id = 8, .x = 450,
                                            .y = 700, .size = 20};
    assert(ahv_touch_bridge_update(&pinch, &frame, 200, body,
                                   sizeof(body), &length));
    assert(body[16] == 2 && body[26] == 2 && body[54] == 3);
    AhvGoodixContact swap = frame.contacts[0];
    frame.contacts[0] = frame.contacts[1];
    frame.contacts[1] = swap;
    frame.contacts[0].x = 500;
    frame.contacts[1].x = 200;
    assert(ahv_touch_bridge_update(&pinch, &frame, 260, body,
                                   sizeof(body), &length));
    assert(body[26] == 3 && body[54] == 2);
    frame.count = 1;
    assert(ahv_touch_bridge_update(&pinch, &frame, 320, body,
                                   sizeof(body), &length));
    assert(body[26] == 3 && body[54] == 2 && body[53] == 7);
    frame.count = 2;
    frame.contacts[1].id = 4;
    assert(ahv_touch_bridge_update(&pinch, &frame, 380, body,
                                   sizeof(body), &length));
    assert(body[26] == 3 && body[54] == 2);
    frame.count = 0;
    assert(ahv_touch_bridge_update(&pinch, &frame, 440, body,
                                   sizeof(body), &length));
    assert(ahv_touch_bridge_full_end(&pinch, 500, body,
                                     sizeof(body), &length));
    assert(!pinch.active_mask && !pinch.needs_full_end);
    return 0;
}
