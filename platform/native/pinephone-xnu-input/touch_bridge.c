/* SPDX-License-Identifier: MIT */
#include "touch_bridge.h"

uint32_t ahv_touch_uptime_ms(uint64_t absolute_ticks)
{
    uint32_t remainder = 0, milliseconds = 0;
    for (unsigned bit = 64; bit != 0; --bit) {
        remainder = (remainder << 1) |
            (uint32_t)((absolute_ticks >> (bit - 1)) & 1u);
        milliseconds <<= 1;
        if (remainder >= 24000u) {
            remainder -= 24000u;
            milliseconds |= 1u;
        }
    }
    return milliseconds;
}

static int16_t motion_velocity(int32_t displacement, uint32_t elapsed_ms)
{
    if (!elapsed_ms || elapsed_ms > 0x7fffffffu) return 0;
    int32_t per_second = displacement * 1000 / (int32_t)elapsed_ms;
    if (per_second > 32767) return 32767;
    if (per_second < -32768) return -32768;
    return (int16_t)per_second;
}

static int emit(AhvTouchBridge *bridge, const AhvMt44Contact *contacts,
                size_t count, uint32_t timestamp_ms, uint8_t *output,
                size_t capacity, size_t *body_length)
{
    size_t encoded = 0;
    if (!ahv_mt44_encode(bridge->frame_number, timestamp_ms,
                        contacts, count, output, capacity, &encoded) ||
        encoded < AHV_MT44_CHECKSUM_BYTES) return 0;
    *body_length = encoded - AHV_MT44_CHECKSUM_BYTES;
    ++bridge->frame_number;
    return 1;
}

int ahv_touch_bridge_update(AhvTouchBridge *bridge,
                            const AhvGoodixFrame *goodix,
                            uint32_t timestamp_ms, uint8_t *output,
                            size_t capacity, size_t *body_length)
{
    if (!bridge || !goodix || !output || !body_length ||
        goodix->count > AHV_GOODIX_MAX_CONTACTS) return 0;
    AhvMt44Contact current[16] = {0};
    AhvMt44Contact events[AHV_MT44_MAX_CONTACTS] = {0};
    uint16_t new_mask = 0;
    size_t count = 0;
    uint8_t last_end_id = bridge->last_end_id;
    uint8_t fingers = 0;
    for (uint8_t id = 0; id < 16u; ++id) {
        if (bridge->active_mask & (1u << id))
            fingers |= (uint8_t)(1u << bridge->prior[id].finger_id);
    }
    for (uint8_t i = 0; i < goodix->count; ++i) {
        const AhvGoodixContact *raw = &goodix->contacts[i];
        if (raw->id > 15u) return 0;
        uint16_t bit = (uint16_t)(1u << raw->id);
        if (new_mask & bit) return 0;
        AhvMt44Contact mapped;
        uint8_t event = (bridge->active_mask & bit) ?
                        AHV_MT44_EVENT_MOVE : AHV_MT44_EVENT_DOWN;
        if (!ahv_mt44_from_goodix(raw, event, &mapped)) continue;
        mapped.finger_id = (event == AHV_MT44_EVENT_MOVE) ?
                          bridge->prior[raw->id].finger_id : 0;
        if (!mapped.finger_id) {
            /* The original HID consumer indexes child events by this
             * identity, independently of path ID. Reserve released slots
             * through this frame and keep each live contact's slot stable.
             * Five identities are recognized; zero is unclassified. */
            mapped.finger_id = 0;
            for (uint8_t slot = 0; slot < AHV_MT44_UI_FINGERS; ++slot) {
                uint8_t finger = (uint8_t)(slot + 2u);
                if (finger > AHV_MT44_UI_FINGERS) finger = 1;
                if (!(fingers & (1u << finger))) {
                    mapped.finger_id = finger;
                    fingers |= (uint8_t)(1u << finger);
                    break;
                }
            }
        }
        if (event == AHV_MT44_EVENT_MOVE) {
            uint32_t elapsed_ms = timestamp_ms -
                bridge->prior_timestamp_ms[raw->id];
            mapped.velocity_x = motion_velocity(
                (int32_t)mapped.x - bridge->prior[raw->id].x, elapsed_ms);
            mapped.velocity_y = motion_velocity(
                (int32_t)mapped.y - bridge->prior[raw->id].y, elapsed_ms);
        }
        if (count >= AHV_MT44_MAX_CONTACTS) return 0;
        new_mask |= bit;
        current[raw->id] = mapped;
        events[count++] = mapped;
    }
    for (uint8_t id = 0; id < 16u; ++id) {
        uint16_t bit = (uint16_t)(1u << id);
        if ((bridge->active_mask & bit) && !(new_mask & bit)) {
            if (count >= AHV_MT44_MAX_CONTACTS) return 0;
            AhvMt44Contact ended = bridge->prior[id];
            ended.event = AHV_MT44_EVENT_END;
            ended.velocity_x = ended.velocity_y = 0;
            ended.radius1 = ended.radius2 = ended.radius3 = 0;
            ended.density = 0;
            events[count++] = ended;
            last_end_id = id;
        }
    }
    if (!count || !emit(bridge, events, count, timestamp_ms,
                        output, capacity, body_length)) return 0;
    bridge->needs_full_end = new_mask == 0u && bridge->active_mask != 0u;
    bridge->last_end_id = last_end_id;
    bridge->active_mask = new_mask;
    for (uint8_t id = 0; id < 16u; ++id) {
        if (new_mask & (1u << id)) {
            bridge->prior[id] = current[id];
            bridge->prior_timestamp_ms[id] = timestamp_ms;
        }
    }
    return 1;
}

int ahv_touch_bridge_full_end(AhvTouchBridge *bridge,
                              uint32_t timestamp_ms, uint8_t *output,
                              size_t capacity, size_t *body_length)
{
    if (!bridge || !output || !body_length || !bridge->needs_full_end ||
        bridge->active_mask) return 0;
    AhvMt44Contact ended = bridge->prior[bridge->last_end_id];
    ended.event = AHV_MT44_EVENT_FULL_END;
    ended.velocity_x = ended.velocity_y = 0;
    ended.radius1 = ended.radius2 = ended.radius3 = 0;
    ended.density = 0;
    if (!emit(bridge, &ended, 1u, timestamp_ms,
              output, capacity, body_length)) return 0;
    bridge->needs_full_end = 0;
    return 1;
}
