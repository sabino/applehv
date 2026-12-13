/* SPDX-License-Identifier: MIT */
#include "camera_sensor.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint8_t exposure, white_balance, frame;
    unsigned reads, writes, fail_read, fail_write, refuse_restore, ignore_white_balance;
} Fixture;
static uint8_t *field(Fixture *f, uint16_t reg)
{
    if (reg == 0x3503) return &f->exposure;
    if (reg == 0x3406) return &f->white_balance;
    assert(reg == 0x3a00); return &f->frame;
}
static int read_reg(void *context, uint16_t reg, uint8_t *value)
{
    Fixture *f = context;
    if (++f->reads == f->fail_read) return -1;
    *value = *field(f, reg); return 0;
}
static int write_reg(void *context, uint16_t reg, uint8_t value)
{
    Fixture *f = context; ++f->writes;
    if (f->refuse_restore && reg == 0x3503 && value == 0xa3) return -1;
    if (!f->ignore_white_balance || reg != 0x3406) *field(f, reg) = value;
    /* Failure can be reported after the sensor already accepted the write. */
    return f->writes == f->fail_write ? -1 : 0;
}
static void init(Fixture *f, AhvCameraSensorIO *io)
{
    *f = (Fixture){.exposure = 0xa3, .white_balance = 0xfb, .frame = 0x7e};
    *io = (AhvCameraSensorIO){f, read_reg, write_reg};
}
int main(void)
{
    Fixture f; AhvCameraSensorIO io; init(&f, &io);
    uint32_t value = 99;
    assert(!ahv_camera_sensor_read_variable(&io, 0x10002, 8, &value) && value == 0);
    assert(!ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff));
    assert(f.exposure == 0xa0 && f.white_balance == 0xfa);
    assert(!ahv_camera_sensor_read_variable(&io, 0x10002, 8, &value) && value == 5);
    unsigned writes = f.writes;
    assert(!ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff) && f.writes == writes);
    assert(!ahv_camera_sensor_write_variable(&io, 0x10002, 8, 4, 0xff));
    assert(f.exposure == 0xa3 && f.white_balance == 0xfa);
    assert(!ahv_camera_sensor_read_variable(&io, 0x10002, 8, &value) && value == 4);
    assert(!ahv_camera_sensor_read_variable(&io, 0x2000c, 8, &value) && value == 0x12);
    assert(!ahv_camera_sensor_write_variable(&io, 0x2000c, 8, 1, 0xff) && f.frame == 0x7a);
    assert(!ahv_camera_sensor_read_variable(&io, 0x2000c, 8, &value) && value == 1);
    writes = f.writes;
    assert(!ahv_camera_sensor_write_variable(&io, 0x10003, 8, 5, 0xff) && f.writes == writes);
    assert(!ahv_camera_sensor_write_variable(&io, 0x2000c, 8, 0x12, 0xff) && f.frame == 0x7e);
    unsigned reads = f.reads;
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 2, 0xff) == AHV_CAMERA_SENSOR_UNSUPPORTED);
    assert(ahv_camera_sensor_write_variable(&io, 0x2000c, 8, 7, 0xff) == AHV_CAMERA_SENSOR_UNSUPPORTED);
    assert(ahv_camera_sensor_write_variable(&io, 0x10003, 8, 3, 0xff) == AHV_CAMERA_SENSOR_UNSUPPORTED);
    assert(ahv_camera_sensor_write_variable(&io, 0x12345, 8, 5, 0xff) == AHV_CAMERA_SENSOR_UNSUPPORTED);
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 16, 5, 0xff) == AHV_CAMERA_SENSOR_ARGUMENT);
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 1) == AHV_CAMERA_SENSOR_ARGUMENT);
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 0x105, 0xff) == AHV_CAMERA_SENSOR_ARGUMENT);
    assert(ahv_camera_sensor_read_variable(&io, 0x12345, 8, &value) == AHV_CAMERA_SENSOR_UNSUPPORTED);
    assert(ahv_camera_sensor_read_variable(&io, 0x10002, 8, 0) == AHV_CAMERA_SENSOR_ARGUMENT);
    assert(f.reads == reads && f.writes == writes + 1);
    init(&f, &io); f.fail_read = 2; value = 99;
    assert(ahv_camera_sensor_read_variable(&io, 0x10002, 8, &value) == AHV_CAMERA_SENSOR_IO_ERROR && value == 99);
    init(&f, &io); f.fail_read = 2;
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff) == AHV_CAMERA_SENSOR_IO_ERROR);
    assert(!f.writes && f.exposure == 0xa3 && f.white_balance == 0xfb);
    init(&f, &io); f.fail_write = 2;
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff) == AHV_CAMERA_SENSOR_IO_ERROR);
    assert(f.exposure == 0xa3 && f.white_balance == 0xfb && f.writes == 4);
    init(&f, &io); f.ignore_white_balance = 1;
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff) == AHV_CAMERA_SENSOR_IO_ERROR);
    assert(f.exposure == 0xa3 && f.white_balance == 0xfb);
    init(&f, &io); f.fail_write = 2; f.refuse_restore = 1;
    assert(ahv_camera_sensor_write_variable(&io, 0x10002, 8, 5, 0xff) == AHV_CAMERA_SENSOR_UNSAFE);
    assert(f.exposure == 0xa0 && f.white_balance == 0xfb);
    init(&f, &io); f.fail_write = 1;
    assert(ahv_camera_sensor_write_variable(&io, 0x2000c, 8, 1, 0xff) == AHV_CAMERA_SENSOR_IO_ERROR);
    assert(f.frame == 0x7e);
    puts("H1ISP sensor variables, masked OV5640 controls, readback and rollback tests passed");
    return 0;
}
