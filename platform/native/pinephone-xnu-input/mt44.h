/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_MT44_H
#define APPLEHV_PINEPHONE_MT44_H

#include <stddef.h>
#include <stdint.h>

#include "goodix.h"

enum {
    AHV_MT44_HEADER_BYTES = 24,
    AHV_MT44_CONTACT_BYTES = 28,
    AHV_MT44_CHECKSUM_BYTES = 2,
    AHV_MT44_MAX_CONTACTS = 10,
    AHV_MT44_UI_FINGERS = 5,
    AHV_MT44_MAX_BYTES = AHV_MT44_HEADER_BYTES +
        AHV_MT44_MAX_CONTACTS * AHV_MT44_CONTACT_BYTES +
        AHV_MT44_CHECKSUM_BYTES,
    AHV_MT44_SENSOR_WIDTH = 4602,
    AHV_MT44_SENSOR_HEIGHT = 7306,
    AHV_MT44_EVENT_FULL_END = 0,
    AHV_MT44_EVENT_DOWN = 3,
    AHV_MT44_EVENT_MOVE = 4,
    AHV_MT44_EVENT_END = 7
};

typedef struct {
    uint8_t id;
    uint8_t event;
    uint8_t finger_id;
    int16_t x;
    int16_t y;
    int16_t velocity_x;
    int16_t velocity_y;
    uint16_t radius1;
    uint16_t radius2;
    uint16_t radius3;
    uint16_t angle;
    uint16_t density;
} AhvMt44Contact;

/* Serialize the original 4A102 MultitouchSupport binary-path payload, not
 * the iPod SPI command/length prefix. On failure, out and encoded_size are
 * unchanged. Caller owns event lifetime and IODataQueue publication.
 */
int ahv_mt44_encode(uint8_t frame_number, uint32_t timestamp_ms,
                   const AhvMt44Contact *contacts, size_t count,
                   uint8_t *out, size_t capacity, size_t *encoded_size);

/* Convert one centered 2x PinePhone panel contact into the provisional N45
 * sensor units used by the working iPod QEMU reference. The Goodix size is
 * not calibrated to Apple radii, so these remain reference constants.
 */
int ahv_mt44_from_goodix(const AhvGoodixContact *goodix, uint8_t event,
                         AhvMt44Contact *contact);

#endif
