/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_PINEPHONE_GOODIX_H
#define APPLEHV_PINEPHONE_GOODIX_H

#include <stddef.h>
#include <stdint.h>

enum {
    AHV_GOODIX_I2C_ADDRESS = 0x5d,
    AHV_GOODIX_REG_VERSION = 0x8140,
    AHV_GOODIX_REG_COORD_STATUS = 0x814e,
    AHV_GOODIX_REG_FIRST_CONTACT = 0x814f,
    AHV_GOODIX_MAX_CONTACTS = 10,
    AHV_GOODIX_CONTACT_BYTES = 8,
    AHV_GOODIX_MAX_FRAME_BYTES =
        1 + AHV_GOODIX_MAX_CONTACTS * AHV_GOODIX_CONTACT_BYTES + 1,
    AHV_GOODIX_PANEL_WIDTH = 720,
    AHV_GOODIX_PANEL_HEIGHT = 1440,
    AHV_GOODIX_VIEW_X = 40,
    AHV_GOODIX_VIEW_Y = 240,
    AHV_GOODIX_VIEW_WIDTH = 640,
    AHV_GOODIX_VIEW_HEIGHT = 960,
    AHV_GOODIX_VIEW_SCALE = 2
};

typedef enum {
    AHV_GOODIX_OK,
    AHV_GOODIX_NOT_READY,
    AHV_GOODIX_OUTSIDE_VIEW,
    AHV_GOODIX_INVALID,
    AHV_GOODIX_UNSUPPORTED,
    AHV_GOODIX_IO_ERROR
} AhvGoodixResult;

typedef struct {
    uint8_t id;
    uint16_t x;
    uint16_t y;
    uint16_t size;
} AhvGoodixContact;

typedef struct {
    uint8_t count;
    uint8_t keys;
    AhvGoodixContact contacts[AHV_GOODIX_MAX_CONTACTS];
} AhvGoodixFrame;

/* Register callbacks must use a 16-bit big-endian register selector and an
 * I2C repeated-start for reads. Return zero only after the whole transfer. */
typedef struct {
    void *context;
    int (*read_register)(void *context, uint8_t address, uint16_t reg,
                         uint8_t *bytes, size_t length);
    int (*write_register)(void *context, uint8_t address, uint16_t reg,
                          const uint8_t *bytes, size_t length);
} AhvGoodixBus;

/* Verify the GT917S product ID without changing controller state. */
AhvGoodixResult ahv_goodix_probe(const AhvGoodixBus *bus);

/* Read one ready coordinate report and acknowledge it only after the complete
 * bounded report has been read and parsed. `frame` is unchanged on failure. */
AhvGoodixResult ahv_goodix_read_frame(const AhvGoodixBus *bus,
                                      AhvGoodixFrame *frame);

/* Parse a contiguous report beginning at 0x814e. Reports have one status byte,
 * up to ten 8-byte contacts and a key byte. A zero-contact report still has
 * one unused contact slot before its key byte. */
AhvGoodixResult ahv_goodix_parse_frame(const uint8_t *bytes, size_t length,
                                       AhvGoodixFrame *frame);

/* Map panel coordinates into the 320x480 guest viewport, centered and scaled
 * 2x. Touches outside the guest viewport are reported as OUTSIDE_VIEW. */
AhvGoodixResult ahv_goodix_map_guest(uint16_t panel_x, uint16_t panel_y,
                                    uint16_t *guest_x, uint16_t *guest_y);

#endif
