/* SPDX-License-Identifier: MIT */
#include "camera_sensor.h"

static int valid(const AhvCameraSensorIO *io, uint32_t bits)
{
    return io && io->read && io->write && bits == 8;
}
int ahv_camera_sensor_read_variable(const AhvCameraSensorIO *io, uint32_t address,
                                     uint32_t bits, uint32_t *value)
{
    if (!valid(io, bits) || !value) return AHV_CAMERA_SENSOR_ARGUMENT;
    uint8_t exposure, white_balance, frame;
    uint32_t result;
    if (address == 0x10002) {
        if (io->read(io->context, 0x3503, &exposure) ||
            io->read(io->context, 0x3406, &white_balance)) return AHV_CAMERA_SENSOR_IO_ERROR;
        /* H1's auto-exposure enable includes the shared AGC/AEC policy. */
        result = (exposure & 3 ? 0u : 1u) | (white_balance & 1 ? 0u : 4u);
    } else if (address == 0x2000c) {
        if (io->read(io->context, 0x3a00, &frame)) return AHV_CAMERA_SENSOR_IO_ERROR;
        result = frame & 4 ? 0x12u : 1u;
    } else return AHV_CAMERA_SENSOR_UNSUPPORTED;
    *value = result;
    return 0;
}
static int transaction(const AhvCameraSensorIO *io, const uint16_t *regs,
                        const uint8_t *masks, const uint8_t *values, unsigned count)
{
    uint8_t old[2], expected[2], got;
    for (unsigned i = 0; i < count; ++i) {
        if (io->read(io->context, regs[i], &old[i])) return AHV_CAMERA_SENSOR_IO_ERROR;
        expected[i] = (uint8_t)((old[i] & ~masks[i]) | values[i]);
    }
    for (unsigned i = 0; i < count; ++i) {
        if (expected[i] != old[i] && io->write(io->context, regs[i], expected[i])) goto rollback;
        if (io->read(io->context, regs[i], &got) || got != expected[i]) goto rollback;
    }
    return 0;
rollback:
    /* A timeout may occur after the device accepted the write. Restore all
     * registers, including the one whose write reported failure. */
    {
        int unsafe = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (io->write(io->context, regs[i], old[i])) unsafe = 1;
            if (io->read(io->context, regs[i], &got) || got != old[i]) unsafe = 1;
        }
        return unsafe ? AHV_CAMERA_SENSOR_UNSAFE : AHV_CAMERA_SENSOR_IO_ERROR;
    }
}
int ahv_camera_sensor_write_variable(const AhvCameraSensorIO *io, uint32_t address,
                                      uint32_t bits, uint32_t value, uint32_t mask)
{
    if (!valid(io, bits) || mask != 0xff || value > 0xff) return AHV_CAMERA_SENSOR_ARGUMENT;
    if (address == 0x10002) {
        if (value & ~5u) return AHV_CAMERA_SENSOR_UNSUPPORTED;
        const uint16_t regs[2] = {0x3503, 0x3406};
        const uint8_t masks[2] = {3, 1};
        const uint8_t values[2] = {value & 1 ? 0 : 3, value & 4 ? 0 : 1};
        return transaction(io, regs, masks, values, 2);
    }
    if (address == 0x2000c) {
        if (value != 1 && value != 0x12) return AHV_CAMERA_SENSOR_UNSUPPORTED;
        const uint16_t reg = 0x3a00;
        const uint8_t mask_bit = 4, frame = value == 1 ? 0 : 4;
        return transaction(io, &reg, &mask_bit, &frame, 1);
    }
    if (address == 0x10003 && value == 5) {
        /* The original sensor applies pending variables with this command.
         * OV5640 writes are immediate; verify the current frame policy. */
        uint32_t current;
        return ahv_camera_sensor_read_variable(io, 0x2000c, 8, &current);
    }
    return AHV_CAMERA_SENSOR_UNSUPPORTED;
}
