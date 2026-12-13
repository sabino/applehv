/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_TOUCH_BRIDGE_H
#define APPLEHV_PINEPHONE_TOUCH_BRIDGE_H

#include "goodix.h"
#include "mt44.h"

typedef struct {
    AhvMt44Contact prior[16];
    uint32_t prior_timestamp_ms[16];
    uint16_t active_mask;
    uint8_t frame_number;
    uint8_t needs_full_end;
    uint8_t last_end_id;
} AhvTouchBridge;

/* The pinned phone timebase is 24 MHz. Return monotonic milliseconds modulo
 * 2^32 without a freestanding 64-bit division runtime dependency. */
uint32_t ahv_touch_uptime_ms(uint64_t absolute_ticks);

/* Build the binary-path body for the original Z2 frame reader. A return of
 * one includes a complete payload and excludes the outer SPI checksum, which
 * the Z2 transport adds. Zero leaves bridge state and output untouched. */
int ahv_touch_bridge_update(AhvTouchBridge *bridge,
                            const AhvGoodixFrame *goodix,
                            uint32_t timestamp_ms, uint8_t *output,
                            size_t capacity, size_t *body_length);

/* Emit the required terminal event after the final contact release even if
 * Goodix has no further ready report. */
int ahv_touch_bridge_full_end(AhvTouchBridge *bridge,
                              uint32_t timestamp_ms, uint8_t *output,
                              size_t capacity, size_t *body_length);

#endif
