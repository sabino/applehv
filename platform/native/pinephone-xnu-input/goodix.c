/* SPDX-License-Identifier: MIT */
#include "goodix.h"

enum {
    GT9XX_STATUS_READY = 0x80,
    GT9XX_CONTACT_COUNT_MASK = 0x0f,
    GT9XX_KEY_PRESENT = 0x10
};

static int bus_read_valid(const AhvGoodixBus *bus)
{
    return bus && bus->read_register;
}

AhvGoodixResult ahv_goodix_probe(const AhvGoodixBus *bus)
{
    static const uint8_t expected_id[4] = {'9', '1', '7', 'S'};
    uint8_t product_id[sizeof(expected_id)];

    if (!bus_read_valid(bus)) {
        return AHV_GOODIX_INVALID;
    }
    if (bus->read_register(bus->context, AHV_GOODIX_I2C_ADDRESS,
                           AHV_GOODIX_REG_VERSION, product_id,
                           sizeof(product_id)) != 0) {
        return AHV_GOODIX_IO_ERROR;
    }
    for (size_t i = 0; i < sizeof(expected_id); ++i) {
        if (product_id[i] != expected_id[i]) return AHV_GOODIX_UNSUPPORTED;
    }
    return AHV_GOODIX_OK;
}

AhvGoodixResult ahv_goodix_parse_frame(const uint8_t *bytes, size_t length,
                                       AhvGoodixFrame *frame)
{
    AhvGoodixFrame parsed = {0};
    uint8_t status;
    size_t slots;
    size_t required;
    uint16_t id_mask = 0;

    if (!bytes || !frame || length == 0 ||
        length > AHV_GOODIX_MAX_FRAME_BYTES) {
        return AHV_GOODIX_INVALID;
    }
    status = bytes[0];
    if ((status & GT9XX_STATUS_READY) == 0) {
        return AHV_GOODIX_NOT_READY;
    }
    parsed.count = status & GT9XX_CONTACT_COUNT_MASK;
    if (parsed.count > AHV_GOODIX_MAX_CONTACTS) {
        return AHV_GOODIX_INVALID;
    }

    /* GT9xx sends an unused point slot on an empty report, followed by the
     * key byte. This matches the controller's fixed initial 10-byte report. */
    slots = parsed.count ? parsed.count : 1;
    required = 1 + slots * AHV_GOODIX_CONTACT_BYTES + 1;
    if (length != required) {
        return AHV_GOODIX_INVALID;
    }

    for (unsigned i = 0; i < parsed.count; ++i) {
        size_t offset = 1 + (size_t)i * AHV_GOODIX_CONTACT_BYTES;
        const uint8_t *point = &bytes[offset];
        uint8_t id = point[0] & 0x0f;
        uint16_t id_bit = (uint16_t)(1u << id);

        if (id_mask & id_bit) {
            return AHV_GOODIX_INVALID;
        }
        id_mask |= id_bit;
        parsed.contacts[i].id = id;
        parsed.contacts[i].x = (uint16_t)(point[1] | ((uint16_t)point[2] << 8));
        parsed.contacts[i].y = (uint16_t)(point[3] | ((uint16_t)point[4] << 8));
        parsed.contacts[i].size = (uint16_t)(point[5] | ((uint16_t)point[6] << 8));
    }
    parsed.keys = (status & GT9XX_KEY_PRESENT)
        ? bytes[1 + slots * AHV_GOODIX_CONTACT_BYTES] : 0;
    *frame = parsed;
    return AHV_GOODIX_OK;
}

AhvGoodixResult ahv_goodix_read_frame(const AhvGoodixBus *bus,
                                      AhvGoodixFrame *frame)
{
    AhvGoodixFrame parsed;
    uint8_t bytes[AHV_GOODIX_MAX_FRAME_BYTES] = {0};
    uint8_t clear_status = 0;
    uint8_t status;
    size_t slots;
    size_t payload_length;
    AhvGoodixResult result;

    if (!bus_read_valid(bus) || !bus->write_register || !frame) {
        return AHV_GOODIX_INVALID;
    }
    if (bus->read_register(bus->context, AHV_GOODIX_I2C_ADDRESS,
                           AHV_GOODIX_REG_COORD_STATUS, &status,
                           sizeof(status)) != 0) {
        return AHV_GOODIX_IO_ERROR;
    }
    if ((status & GT9XX_STATUS_READY) == 0) {
        return AHV_GOODIX_NOT_READY;
    }
    if ((status & GT9XX_CONTACT_COUNT_MASK) > AHV_GOODIX_MAX_CONTACTS) {
        return AHV_GOODIX_INVALID;
    }

    slots = (status & GT9XX_CONTACT_COUNT_MASK) ?
        (status & GT9XX_CONTACT_COUNT_MASK) : 1;
    payload_length = slots * AHV_GOODIX_CONTACT_BYTES + 1;
    bytes[0] = status;
    if (bus->read_register(bus->context, AHV_GOODIX_I2C_ADDRESS,
                           AHV_GOODIX_REG_FIRST_CONTACT, &bytes[1],
                           payload_length) != 0) {
        return AHV_GOODIX_IO_ERROR;
    }
    result = ahv_goodix_parse_frame(bytes, 1 + payload_length, &parsed);
    if (result != AHV_GOODIX_OK) {
        return result;
    }
    if (bus->write_register(bus->context, AHV_GOODIX_I2C_ADDRESS,
                            AHV_GOODIX_REG_COORD_STATUS, &clear_status,
                            sizeof(clear_status)) != 0) {
        return AHV_GOODIX_IO_ERROR;
    }
    *frame = parsed;
    return AHV_GOODIX_OK;
}

AhvGoodixResult ahv_goodix_map_guest(uint16_t panel_x, uint16_t panel_y,
                                    uint16_t *guest_x, uint16_t *guest_y)
{
    if (!guest_x || !guest_y) {
        return AHV_GOODIX_INVALID;
    }
    if (panel_x >= AHV_GOODIX_PANEL_WIDTH ||
        panel_y >= AHV_GOODIX_PANEL_HEIGHT ||
        panel_x < AHV_GOODIX_VIEW_X ||
        panel_x >= AHV_GOODIX_VIEW_X + AHV_GOODIX_VIEW_WIDTH ||
        panel_y < AHV_GOODIX_VIEW_Y ||
        panel_y >= AHV_GOODIX_VIEW_Y + AHV_GOODIX_VIEW_HEIGHT) {
        return AHV_GOODIX_OUTSIDE_VIEW;
    }
    *guest_x = (uint16_t)((panel_x - AHV_GOODIX_VIEW_X) /
                         AHV_GOODIX_VIEW_SCALE);
    *guest_y = (uint16_t)((panel_y - AHV_GOODIX_VIEW_Y) /
                         AHV_GOODIX_VIEW_SCALE);
    return AHV_GOODIX_OK;
}
