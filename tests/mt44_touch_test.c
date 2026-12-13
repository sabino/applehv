/* SPDX-License-Identifier: MIT */
#include "mt44.h"

#include <assert.h>
#include <string.h>

static const uint8_t reference_down[54] = {
    0x44,0x00,0x18,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x1c,0x00,0x00,0x00,0x00,0x00,0x00,
    0x01,0x03,0x02,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x94,0x02,0x44,0x02,0x75,0x4b,0x64,0x00,0x96,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x16,0x03
};

static const uint8_t reference_up[54] = {
    0x44,0x01,0x18,0x00,0x64,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x01,0x1c,0x00,0x00,0x00,0x00,0x00,0x00,
    0x01,0x07,0x02,0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x75,0x4b,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0xa9,0x01
};

int main(void)
{
    uint8_t out[AHV_MT44_MAX_BYTES];
    size_t length = 0;
    AhvGoodixContact raw = {.id = 0, .x = 40, .y = 1199, .size = 10};
    AhvMt44Contact touch;
    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_DOWN, &touch));
    assert(touch.id == 1 && touch.x == 0 && touch.y == 0);
    assert(ahv_mt44_encode(0, 0, &touch, 1, out, sizeof(out), &length));
    assert(length == sizeof(reference_down));
    assert(memcmp(out, reference_down, length) == 0);

    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_END, &touch));
    assert(ahv_mt44_encode(1, 100, &touch, 1, out, sizeof(out), &length));
    assert(length == sizeof(reference_up));
    assert(memcmp(out, reference_up, length) == 0);

    raw.x = 679;
    raw.y = 240;
    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_MOVE, &touch));
    assert(touch.x == AHV_MT44_SENSOR_WIDTH);
    assert(touch.y == AHV_MT44_SENSOR_HEIGHT);
    assert(ahv_mt44_encode(2, 200, &touch, 1, out, sizeof(out), &length));

    /* A point near the physical slider at (144,1094) becomes guest
     * (52,427), then path (750,793) after the Z2 Y inversion. The
     * display's centered 2x viewport must not be stretched to the panel. */
    raw.x = 144;
    raw.y = 1094;
    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_DOWN, &touch));
    assert(touch.id == 1);
    assert(touch.x == 52 * AHV_MT44_SENSOR_WIDTH / 319);
    assert(touch.y == 52 * AHV_MT44_SENSOR_HEIGHT / 479);
    assert(touch.x == 750 && touch.y == 793);
    raw.x = 418;
    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_MOVE, &touch));
    assert(touch.x == 189 * AHV_MT44_SENSOR_WIDTH / 319);
    assert(touch.y == 52 * AHV_MT44_SENSOR_HEIGHT / 479);

    raw.id = 1;
    assert(ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_MOVE, &touch));
    assert(touch.id == 2);

    uint8_t before[sizeof(out)];
    memcpy(before, out, sizeof(out));
    size_t before_length = length;
    assert(!ahv_mt44_encode(3, 300, &touch, 1, out, 53, &length));
    assert(length == before_length);
    assert(memcmp(out, before, sizeof(out)) == 0);

    AhvMt44Contact duplicate[2] = {touch, touch};
    assert(!ahv_mt44_encode(3, 300, duplicate, 2, out,
                            sizeof(out), &length));
    assert(memcmp(out, before, sizeof(out)) == 0);
    duplicate[1].id = 3;
    /* Different path IDs with one shared finger label would lose a child
     * event in the original consumer; refuse that malformed payload. */
    assert(!ahv_mt44_encode(3, 300, duplicate, 2, out,
                            sizeof(out), &length));
    assert(memcmp(out, before, sizeof(out)) == 0);
    duplicate[1].finger_id = 3;
    assert(ahv_mt44_encode(3, 300, duplicate, 2, out,
                           sizeof(out), &length));
    assert(out[16] == 2 && out[26] == 2 && out[54] == 3);

    raw.x = 39;
    assert(!ahv_mt44_from_goodix(&raw, AHV_MT44_EVENT_MOVE, &touch));
    return 0;
}
