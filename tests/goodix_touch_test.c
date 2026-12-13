#include "goodix.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t product_id[4];
    uint8_t status;
    uint8_t payload[AHV_GOODIX_MAX_FRAME_BYTES - 1];
    size_t payload_length;
    unsigned status_reads;
    unsigned payload_reads;
    unsigned writes;
    unsigned fail_product;
    unsigned fail_payload;
    unsigned fail_ack;
} MockBus;

static int read_register(void *context, uint8_t address, uint16_t reg,
                         uint8_t *bytes, size_t length)
{
    MockBus *mock = context;
    assert(address == AHV_GOODIX_I2C_ADDRESS);
    if (reg == AHV_GOODIX_REG_VERSION) {
        assert(length == sizeof(mock->product_id));
        if (mock->fail_product) {
            return -1;
        }
        memcpy(bytes, mock->product_id, length);
        return 0;
    }
    if (reg == AHV_GOODIX_REG_COORD_STATUS) {
        assert(length == 1);
        mock->status_reads++;
        bytes[0] = mock->status;
        return 0;
    }
    if (reg == AHV_GOODIX_REG_FIRST_CONTACT) {
        mock->payload_reads++;
        assert(length == mock->payload_length);
        if (mock->fail_payload) {
            return -1;
        }
        memcpy(bytes, mock->payload, length);
        return 0;
    }
    assert(!"unexpected register read");
    return -1;
}

static int write_register(void *context, uint8_t address, uint16_t reg,
                          const uint8_t *bytes, size_t length)
{
    MockBus *mock = context;
    assert(address == AHV_GOODIX_I2C_ADDRESS);
    assert(reg == AHV_GOODIX_REG_COORD_STATUS && length == 1 && bytes[0] == 0);
    mock->writes++;
    if (mock->fail_ack) {
        return -1;
    }
    mock->status = 0;
    return 0;
}

static void put_contact(uint8_t *point, uint8_t id, uint16_t x, uint16_t y,
                        uint16_t size)
{
    point[0] = id;
    point[1] = (uint8_t)x;
    point[2] = (uint8_t)(x >> 8);
    point[3] = (uint8_t)y;
    point[4] = (uint8_t)(y >> 8);
    point[5] = (uint8_t)size;
    point[6] = (uint8_t)(size >> 8);
    point[7] = 0;
}

static void test_probe(void)
{
    MockBus mock = {.product_id = {'9', '1', '7', 'S'}};
    AhvGoodixBus bus = {&mock, read_register, write_register};
    assert(ahv_goodix_probe(&bus) == AHV_GOODIX_OK);
    mock.product_id[3] = '1';
    assert(ahv_goodix_probe(&bus) == AHV_GOODIX_UNSUPPORTED);
    mock.fail_product = 1;
    assert(ahv_goodix_probe(&bus) == AHV_GOODIX_IO_ERROR);
    assert(ahv_goodix_probe(NULL) == AHV_GOODIX_INVALID);
    bus.read_register = NULL;
    assert(ahv_goodix_probe(&bus) == AHV_GOODIX_INVALID);
}

static void test_parse_reports(void)
{
    uint8_t report[AHV_GOODIX_MAX_FRAME_BYTES] = {0};
    AhvGoodixFrame frame;
    memset(&frame, 0xa5, sizeof(frame));
    report[0] = 0x80 | 0x10 | 2;
    put_contact(&report[1], 3, 100, 200, 9);
    put_contact(&report[1 + AHV_GOODIX_CONTACT_BYTES], 8, 719, 1439, 17);
    report[1 + 2 * AHV_GOODIX_CONTACT_BYTES] = 0x05;
    assert(ahv_goodix_parse_frame(report, 18, &frame) == AHV_GOODIX_OK);
    assert(frame.count == 2 && frame.keys == 0x05);
    assert(frame.contacts[0].id == 3 && frame.contacts[0].x == 100 &&
           frame.contacts[0].y == 200 && frame.contacts[0].size == 9);
    assert(frame.contacts[1].id == 8 && frame.contacts[1].x == 719 &&
           frame.contacts[1].y == 1439 && frame.contacts[1].size == 17);

    report[0] = 0x80 | 0x10;
    memset(&report[1], 0, 8);
    report[9] = 0x40;
    assert(ahv_goodix_parse_frame(report, 10, &frame) == AHV_GOODIX_OK);
    assert(frame.count == 0 && frame.keys == 0x40);

    report[0] = 1;
    assert(ahv_goodix_parse_frame(report, 1, &frame) == AHV_GOODIX_NOT_READY);
    report[0] = 0x80 | 2;
    assert(ahv_goodix_parse_frame(report, 17, &frame) == AHV_GOODIX_INVALID);
    report[0] = 0x80 | 1;
    assert(ahv_goodix_parse_frame(report, 11, &frame) == AHV_GOODIX_INVALID);
    assert(ahv_goodix_parse_frame(report, AHV_GOODIX_MAX_FRAME_BYTES + 1,
                                  &frame) == AHV_GOODIX_INVALID);
    report[0] = 0x80 | 2;
    put_contact(&report[1], 4, 1, 2, 3);
    put_contact(&report[9], 4, 5, 6, 7);
    assert(ahv_goodix_parse_frame(report, 18, &frame) == AHV_GOODIX_INVALID);
    report[0] = 0x80 | 11;
    assert(ahv_goodix_parse_frame(report, 10, &frame) == AHV_GOODIX_INVALID);
    assert(ahv_goodix_parse_frame(NULL, 10, &frame) == AHV_GOODIX_INVALID);
}

static void test_i2c_read_and_ack(void)
{
    MockBus mock = {
        .product_id = {'9', '1', '7', 'S'},
        .status = 0x80 | 1,
        .payload_length = AHV_GOODIX_CONTACT_BYTES + 1
    };
    AhvGoodixBus bus = {&mock, read_register, write_register};
    AhvGoodixFrame frame;
    memset(&frame, 0x5a, sizeof(frame));
    put_contact(mock.payload, 2, 123, 456, 12);
    mock.payload[AHV_GOODIX_CONTACT_BYTES] = 0;
    assert(ahv_goodix_read_frame(&bus, &frame) == AHV_GOODIX_OK);
    assert(mock.status_reads == 1 && mock.payload_reads == 1 && mock.writes == 1);
    assert(mock.status == 0 && frame.count == 1 && frame.contacts[0].id == 2 &&
           frame.contacts[0].x == 123 && frame.contacts[0].y == 456);

    mock.status = 0;
    mock.payload_reads = mock.writes = 0;
    assert(ahv_goodix_read_frame(&bus, &frame) == AHV_GOODIX_NOT_READY);
    assert(mock.payload_reads == 0 && mock.writes == 0);

    mock.status = 0x80 | 1;
    mock.fail_payload = 1;
    memset(&frame, 0x5a, sizeof(frame));
    AhvGoodixFrame original;
    memset(&original, 0x5a, sizeof(original));
    unsigned writes_before = mock.writes;
    assert(ahv_goodix_read_frame(&bus, &frame) == AHV_GOODIX_IO_ERROR);
    assert(mock.writes == writes_before &&
           memcmp(&frame, &original, sizeof(frame)) == 0);

    mock.fail_payload = 0;
    mock.fail_ack = 1;
    assert(ahv_goodix_read_frame(&bus, &frame) == AHV_GOODIX_IO_ERROR);
    assert(memcmp(&frame, &original, sizeof(frame)) == 0);
}

static void test_centered_viewport_map(void)
{
    uint16_t x = 0xffff;
    uint16_t y = 0xffff;
    assert(ahv_goodix_map_guest(40, 240, &x, &y) == AHV_GOODIX_OK);
    assert(x == 0 && y == 0);
    assert(ahv_goodix_map_guest(360, 720, &x, &y) == AHV_GOODIX_OK);
    assert(x == 160 && y == 240);
    assert(ahv_goodix_map_guest(679, 1199, &x, &y) == AHV_GOODIX_OK);
    assert(x == 319 && y == 479);
    x = y = 0xffff;
    assert(ahv_goodix_map_guest(39, 240, &x, &y) == AHV_GOODIX_OUTSIDE_VIEW);
    assert(ahv_goodix_map_guest(680, 240, &x, &y) == AHV_GOODIX_OUTSIDE_VIEW);
    assert(ahv_goodix_map_guest(40, 239, &x, &y) == AHV_GOODIX_OUTSIDE_VIEW);
    assert(ahv_goodix_map_guest(40, 1200, &x, &y) == AHV_GOODIX_OUTSIDE_VIEW);
    assert(ahv_goodix_map_guest(720, 1440, &x, &y) == AHV_GOODIX_OUTSIDE_VIEW);
    assert(x == 0xffff && y == 0xffff);
    assert(ahv_goodix_map_guest(40, 240, NULL, &y) == AHV_GOODIX_INVALID);
}

int main(void)
{
    test_probe();
    test_parse_reports();
    test_i2c_read_and_ack();
    test_centered_viewport_map();
    puts("goodix_touch_test: PASS");
    return 0;
}
