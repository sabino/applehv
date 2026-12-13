/* SPDX-License-Identifier: MIT */
#include "mt44.h"

static void put16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)value;
    out[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *out, uint32_t value)
{
    put16(out, (uint16_t)value);
    put16(out + 2, (uint16_t)(value >> 16));
}

static int valid_event(uint8_t event)
{
    return event == AHV_MT44_EVENT_FULL_END ||
        event == AHV_MT44_EVENT_DOWN ||
        event == AHV_MT44_EVENT_MOVE ||
        event == AHV_MT44_EVENT_END;
}

int ahv_mt44_encode(uint8_t frame_number, uint32_t timestamp_ms,
                   const AhvMt44Contact *contacts, size_t count,
                   uint8_t *out, size_t capacity, size_t *encoded_size)
{
    if (!contacts || !out || !encoded_size || !count ||
        count > AHV_MT44_MAX_CONTACTS) {
        return 0;
    }
    const size_t length = AHV_MT44_HEADER_BYTES +
        count * AHV_MT44_CONTACT_BYTES + AHV_MT44_CHECKSUM_BYTES;
    if (capacity < length) {
        return 0;
    }
    uint32_t seen = 0;
    uint32_t fingers = 0;
    for (size_t i = 0; i < count; ++i) {
        const AhvMt44Contact *contact = &contacts[i];
        if (contact->id < 1 || contact->id > 16 ||
            (seen & (1u << contact->id)) ||
            !valid_event(contact->event) ||
            contact->finger_id > AHV_MT44_UI_FINGERS ||
            contact->x < 0 || contact->x > AHV_MT44_SENSOR_WIDTH ||
            contact->y < 0 || contact->y > AHV_MT44_SENSOR_HEIGHT) {
            return 0;
        }
        seen |= 1u << contact->id;
        if (contact->finger_id &&
            (contact->event == AHV_MT44_EVENT_DOWN ||
             contact->event == AHV_MT44_EVENT_MOVE)) {
            uint32_t bit = 1u << contact->finger_id;
            if (fingers & bit) return 0;
            fingers |= bit;
        }
    }
    for (size_t i = 0; i < length; ++i) {
        out[i] = 0;
    }
    out[0] = 0x44;
    out[1] = frame_number;
    out[2] = AHV_MT44_HEADER_BYTES;
    put32(out + 4, timestamp_ms);
    out[16] = (uint8_t)count;
    out[17] = AHV_MT44_CONTACT_BYTES;
    for (size_t i = 0; i < count; ++i) {
        const AhvMt44Contact *contact = &contacts[i];
        uint8_t *entry = out + AHV_MT44_HEADER_BYTES +
            i * AHV_MT44_CONTACT_BYTES;
        entry[0] = contact->id;
        entry[1] = contact->event;
        entry[2] = contact->finger_id;
        entry[3] = 1;
        put16(entry + 4, (uint16_t)contact->x);
        put16(entry + 6, (uint16_t)contact->y);
        put16(entry + 8, (uint16_t)contact->velocity_x);
        put16(entry + 10, (uint16_t)contact->velocity_y);
        put16(entry + 12, contact->radius2);
        put16(entry + 14, contact->radius3);
        put16(entry + 16, contact->angle);
        put16(entry + 18, contact->radius1);
        put16(entry + 20, contact->density);
    }
    uint16_t sum = 0;
    for (size_t i = 0; i < length - AHV_MT44_CHECKSUM_BYTES; ++i) {
        sum = (uint16_t)(sum + out[i]);
    }
    put16(out + length - AHV_MT44_CHECKSUM_BYTES, sum);
    *encoded_size = length;
    return 1;
}

int ahv_mt44_from_goodix(const AhvGoodixContact *goodix, uint8_t event,
                         AhvMt44Contact *contact)
{
    uint16_t guest_x;
    uint16_t guest_y;
    if (!goodix || !contact || goodix->id > 15 || !valid_event(event) ||
        ahv_goodix_map_guest(goodix->x, goodix->y,
                             &guest_x, &guest_y) != AHV_GOODIX_OK) {
        return 0;
    }
    AhvMt44Contact mapped = {0};
    /* The working Z2 reference uses path ID 1 for its first contact. */
    mapped.id = (uint8_t)(goodix->id + 1u);
    mapped.event = event;
    mapped.finger_id = 2;
    mapped.x = (int16_t)((uint32_t)guest_x * AHV_MT44_SENSOR_WIDTH / 319u);
    /* Z2 surface Y increases from the bottom of the displayed viewport. */
    mapped.y = (int16_t)((uint32_t)(479u - guest_y) *
                         AHV_MT44_SENSOR_HEIGHT / 479u);
    mapped.angle = 19317;
    if (event == AHV_MT44_EVENT_DOWN || event == AHV_MT44_EVENT_MOVE) {
        mapped.radius1 = 100;
        mapped.radius2 = 660;
        mapped.radius3 = 580;
        mapped.density = 150;
    }
    *contact = mapped;
    return 1;
}
