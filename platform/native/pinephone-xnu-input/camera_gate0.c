/* SPDX-License-Identifier: MIT */
/* Original implementation. Register provenance and board-specific Linux
 * voltage selection: docs/94-pinephone-camera-gate0.md. */
#include "camera_gate0.h"
#include <stddef.h>

enum { MCLK = 0x134, PC_CFG = 0x848, PC_DATA = 0x858,
       PD_CFG = 0x86c, PD_DATA = 0x87c, PE_CFG0 = 0x890,
       PE_CFG1 = 0x894, PE_CFG2 = 0x898, PE_DATA = 0x8a0,
       SCL = 12, SDA = 13, HALF_TICKS = 72, WAIT_TICKS = 24000 };
/* AXP803 ALDO1/DLDO3/ELDO3: Linux PinePhone 1.8/2.8/1.8 V.
 * The schematic's ALDO1 annotation says 2.8 V; use the actual Linux board
 * configuration, not that conflicting annotation (see the research record).
 * Preserve all unrelated voltage/enable bits. */
static const uint8_t pmic_regs[] = {0x28, 0x17, 0x1b, 0x12, 0x13};
static const uint8_t pmic_masks[] = {31, 31, 31, 0x24, 0x20};
static const uint8_t pmic_values[] = {11, 21, 22, 0x24, 0x20};
static const uint32_t mmio_regs[] = {
    MCLK, PC_CFG, PC_DATA, PD_CFG, PD_DATA,
    PE_CFG0, PE_CFG1, PE_CFG2, PE_DATA
};
static const uint32_t mmio_masks[] = {
    0x871f, 7, 1, 7u << 12, 1u << 3,
    7u << 4, (7u << 16) | (7u << 20), 0x77,
    (1u << SDA) | (1u << SCL) | (3u << 16)
};

static void masked(const AhvCameraIO *io, uint32_t reg,
                   uint32_t mask, uint32_t value)
{
    io->write(io->context, reg,
              (io->read(io->context, reg) & ~mask) | (value & mask));
}
static int pmic_set(const AhvCameraIO *io, unsigned index, uint8_t value)
{
    uint8_t old, check;
    if (!io->pmic_read(io->context, pmic_regs[index], &old)) return 0;
    /* A verified inherited rail needs no write or enable transition. */
    if ((old & pmic_masks[index]) == (value & pmic_masks[index])) return 1;
    return io->pmic_write(io->context, pmic_regs[index],
                         (old & ~pmic_masks[index]) |
                         (value & pmic_masks[index])) &&
           io->pmic_read(io->context, pmic_regs[index], &check) &&
           (check & pmic_masks[index]) == (value & pmic_masks[index]);
}
/* Low = output latch zero; high = input/high impedance. Never push high. */
static void line(const AhvCameraIO *io, unsigned pin, int high)
{
    masked(io, PE_DATA, 1u << pin, 0);
    unsigned shift = (pin - 8u) * 4u;
    masked(io, PE_CFG1, 7u << shift, high ? 0u : 1u << shift);
}
static int sample(const AhvCameraIO *io, unsigned pin)
{
    return !!(io->read(io->context, PE_DATA) & (1u << pin));
}
static int tick(const AhvCameraIO *io)
{
    return io->delay(io->context, HALF_TICKS) ? 0 : AHV_CAMERA_TIMEOUT;
}
static int high_clock(const AhvCameraIO *io)
{
    line(io, SCL, 1);
    uint64_t start = io->counter(io->context);
    for (unsigned n = 0; n < 100000; ++n) {
        if (sample(io, SCL)) return tick(io);
        if (io->counter(io->context) - start >= WAIT_TICKS) break;
    }
    return AHV_CAMERA_TIMEOUT;
}
static int start(const AhvCameraIO *io)
{
    line(io, SDA, 1);
    int rc = high_clock(io);
    if (rc) return rc;
    if (!sample(io, SDA)) return AHV_CAMERA_BUS;
    line(io, SDA, 0);
    rc = tick(io);
    line(io, SCL, 0);
    return rc;
}
static int stop(const AhvCameraIO *io)
{
    line(io, SCL, 0); line(io, SDA, 0);
    int rc = tick(io);
    if (!rc) rc = high_clock(io);
    line(io, SDA, 1);
    if (!rc) rc = tick(io);
    if (!rc && !sample(io, SDA)) rc = AHV_CAMERA_BUS;
    return rc;
}
static int send(const AhvCameraIO *io, uint8_t value)
{
    for (unsigned n = 0; n < 8; ++n) {
        line(io, SDA, !!(value & (0x80u >> n)));
        int rc = tick(io);
        if (!rc) rc = high_clock(io);
        line(io, SCL, 0);
        if (rc) return rc;
    }
    line(io, SDA, 1);
    int rc = tick(io);
    if (!rc) rc = high_clock(io);
    if (!rc && sample(io, SDA)) rc = AHV_CAMERA_NACK;
    line(io, SCL, 0);
    return rc;
}
int ahv_camera_read_register(const AhvCameraIO *io, uint16_t reg, uint8_t *value)
{
    int rc = start(io);
    if (!rc) rc = send(io, 0x78); /* reset address 0x3c, write register index */
    if (!rc) rc = send(io, (uint8_t)(reg >> 8));
    if (!rc) rc = send(io, (uint8_t)reg);
    if (!rc) rc = start(io);
    if (!rc) rc = send(io, 0x79);
    uint8_t data = 0;
    for (unsigned n = 0; !rc && n < 8; ++n) {
        line(io, SDA, 1);
        rc = tick(io);
        if (!rc) rc = high_clock(io);
        if (!rc) data = (uint8_t)((data << 1) | sample(io, SDA));
        line(io, SCL, 0);
    }
    if (!rc) { /* final byte: master NACK */
        line(io, SDA, 1);
        rc = tick(io);
        if (!rc) rc = high_clock(io);
        line(io, SCL, 0);
    }
    int stop_rc = stop(io);
    if (!rc) rc = stop_rc;
    if (!rc) *value = data;
    return rc;
}
int ahv_camera_write_register(const AhvCameraIO *io, uint16_t reg, uint8_t value)
{
    int rc = start(io);
    if (!rc) rc = send(io, 0x78);
    if (!rc) rc = send(io, (uint8_t)(reg >> 8));
    if (!rc) rc = send(io, (uint8_t)reg);
    if (!rc) rc = send(io, value);
    int ended = stop(io);
    return rc ? rc : ended;
}
int ahv_camera_power_begin(AhvCameraPower *power, const AhvCameraIO *io,
                           int require_off)
{
    if (!power || power->active) return AHV_CAMERA_ARGUMENT;
    *power = (AhvCameraPower){0};
    AhvCameraResult *result = &power->result;
    *result = (AhvCameraResult){.error = AHV_CAMERA_ARGUMENT, .address = 0x3c};
    if (!io || !io->read || !io->write || !io->pmic_read || !io->pmic_write ||
        !io->counter || !io->delay) return result->error;
    power->io = *io;
    uint32_t *saved = power->saved;
    result->stage = 1;
    for (unsigned n = 0; n < 5; ++n) {
        if (!io->pmic_read(io->context, pmic_regs[n], &result->pmic_before[n])) {
            result->power_rejection = AHV_CAMERA_POWER_REJECT_READ;
            return result->error = AHV_CAMERA_POWER;
        }
        result->pmic_read_mask |= (uint8_t)(1u << n);
    }
    for (unsigned n = 0; n < sizeof(power->saved)/sizeof(power->saved[0]); ++n)
        saved[n] = io->read(io->context, mmio_regs[n]);
    /* Do not retune a rail that was already enabled at another voltage. */
    uint8_t ctrl2 = result->pmic_before[3], ctrl3 = result->pmic_before[4];
    uint8_t off_mask = require_off == AHV_CAMERA_ADOPT_ANALOG ? 4u :
                       require_off ? 0x24u : 0u;
    if (ctrl2 & off_mask) {
        result->power_rejection = AHV_CAMERA_POWER_REJECT_ENABLED;
        return result->error = AHV_CAMERA_POWER;
    }
    if (((ctrl3 & 0x20) && (result->pmic_before[0] & 31) != 11) ||
        ((ctrl2 & 0x20) && (result->pmic_before[1] & 31) != 21) ||
        ((ctrl2 & 4) && (result->pmic_before[2] & 31) != 22)) {
        result->power_rejection = AHV_CAMERA_POWER_REJECT_VOLTAGE;
        return result->error = AHV_CAMERA_POWER;
    }
    /* Isolate front: active-low PE16 reset; PE17 standby high. Rear PD3
     * active-low reset; PC0 powerdown high. Set latches before directions. */
    power->active = 1;
    masked(io, PE_DATA, 3u << 16, 0);
    masked(io, PE_CFG2, 0x77, 0x01);
    masked(io, PD_DATA, 8, 0); masked(io, PD_CFG, 7u << 12, 1u << 12);
    masked(io, PC_DATA, 1, 0); masked(io, PC_CFG, 7, 0);
    result->stage = 2;
    /* Sensor xclk first, then regulators, as mainline set_power_on does.
     * 24 MHz oscillator parent, M=1, only the MCLK half of CSI_CLK touched. */
    masked(io, PE_CFG0, 7u << 4, 2u << 4);
    masked(io, MCLK, 0x871f, 0x8000);
    int rc = AHV_CAMERA_POWER;
    for (unsigned n = 0; n < 5; ++n)
        if (!pmic_set(io, n, pmic_values[n])) goto restore;
    result->stage = 3;
    rc = AHV_CAMERA_TIMEOUT;
    if (!io->delay(io->context, 120000)) goto restore; /* t2 >= 5 ms */
    masked(io, PC_CFG, 7, 1); /* open-drain powerdown low */
    if (!io->delay(io->context, 24000)) goto restore; /* t3 >= 1 ms */
    masked(io, PD_CFG, 7u << 12, 0); /* release RESETB to external pull-up */
    if (!io->delay(io->context, 480000)) goto restore; /* t4 >= 20 ms */
    result->stage = 4;
    rc = ahv_camera_read_register(io, 0x300a, &result->id_high);
    if (!rc) { result->stage = 5; rc = ahv_camera_read_register(io, 0x300b, &result->id_low); }
    if (!rc && (result->id_high != 0x56 || result->id_low != 0x40)) rc = AHV_CAMERA_ID;
    if (!rc) return result->error = 0;
restore:
    result->error = rc;
    return ahv_camera_power_end(power);
}
int ahv_camera_power_end(AhvCameraPower *power)
{
    if (!power) return AHV_CAMERA_ARGUMENT;
    AhvCameraResult *result = &power->result;
    if (!power->active)
        return result->restore_error ? result->restore_error : result->error;
    const AhvCameraIO *io = &power->io;
    uint32_t *saved = power->saved;
    result->restore_error = 0;
    result->restore_pmic_mask = 0;
    result->restore_mmio_mask = 0;
    /* Assert reset/standby before disabling rails. Restore only owned masks;
     * callback readback failures remain failures, including during rollback. */
    masked(io, PC_CFG, 7, 0); masked(io, PD_DATA, 8, 0);
    masked(io, PD_CFG, 7u << 12, 1u << 12);
    masked(io, MCLK, 0x8000, 0);
    for (unsigned k = 0; k < 5; ++k) {
        unsigned n = (k + 3) % 5, attempt = 0;
        /* Transfer errors can be transient. A bounded retry still requires
         * actual masked readback and never converts permanent failure to OK. */
        while (!pmic_set(io, n, result->pmic_before[n]))
            if (++attempt == 3) {
                result->restore_pmic_mask |= (uint8_t)(1u << n);
                break;
            }
    }
    /* Restore data latches before output directions; clock last. */
    static const unsigned order[] = {2,4,8,1,3,5,6,7,0};
    for (unsigned n = 0; n < sizeof(order)/sizeof(order[0]); ++n) {
        unsigned k = order[n]; masked(io, mmio_regs[k], mmio_masks[k], saved[k]);
    }
    for (unsigned n = 0; n < sizeof(power->saved)/sizeof(power->saved[0]); ++n) {
        uint32_t mask = mmio_masks[n];
        /* PIO DAT reads pad levels, not an independent output-latch copy.
         * Compare data only for pins restored as GPIO outputs. */
        if (n == 8) {
            for (unsigned pin = SDA; pin >= SCL; --pin)
                if (((saved[6] >> ((pin - 8u) * 4u)) & 7u) != 1u)
                    mask &= ~(1u << pin);
            if ((saved[7] & 7u) != 1u) mask &= ~(1u << 16);
            if (((saved[7] >> 4) & 7u) != 1u) mask &= ~(1u << 17);
        }
        if (n == 2 && (saved[1] & 7u) != 1u) mask = 0;
        if (n == 4 && ((saved[3] >> 12) & 7u) != 1u) mask = 0;
        if ((io->read(io->context, mmio_regs[n]) & mask) != (saved[n] & mask))
            result->restore_mmio_mask |= (uint16_t)(1u << n);
    }
    for (unsigned n = 0; n < 5; ++n)
        if (!io->pmic_read(io->context, pmic_regs[n], &result->pmic_after[n]) ||
            ((result->pmic_after[n] ^ result->pmic_before[n]) & pmic_masks[n]))
            result->restore_pmic_mask |= (uint8_t)(1u << n);
    if (result->restore_pmic_mask || result->restore_mmio_mask)
        result->restore_error = AHV_CAMERA_RESTORE;
    result->restored = !result->restore_error;
    power->active = !result->restored;
    return result->restore_error ? result->restore_error : result->error;
}
int ahv_camera_power_cleanup(AhvCameraPower *power)
{
    if (!power) return AHV_CAMERA_ARGUMENT;
    (void)ahv_camera_power_end(power);
    return power->result.restore_error;
}
int ahv_camera_powered_run(const AhvCameraIO *io, AhvCameraResult *result,
                          int require_off,
                          int (*operation)(const AhvCameraIO *, void *), void *context)
{
    if (!result) return AHV_CAMERA_ARGUMENT;
    AhvCameraPower power = {0};
    int rc = ahv_camera_power_begin(&power, io, require_off);
    if (!rc && operation) power.result.error = operation(io, context);
    rc = ahv_camera_power_end(&power);
    *result = power.result;
    return rc;
}
int ahv_camera_gate0(const AhvCameraIO *io, AhvCameraResult *result)
{
    return ahv_camera_powered_run(io, result, 0, NULL, NULL);
}
