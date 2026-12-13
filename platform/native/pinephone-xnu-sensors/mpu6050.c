/* SPDX-License-Identifier: MIT */
/* Original register protocol. Register facts: pinned Linux inv_mpu6050
 * sources cited in docs/drafts/7e18-sensors-coverage.md.
 * No Linux driver code or Apple implementation is incorporated. */
#include "mpu6050.h"
#include <limits.h>

enum { ADDRESS = 0x68, WHOAMI = 0x75, CONFIG = 0x1c,
       POWER1 = 0x6b, POWER2 = 0x6c, STATUS = 0x3a, ACCEL = 0x3b };
static const uint8_t registers[3] = {POWER1, POWER2, CONFIG};
static const uint8_t owned_masks[3] = {0x60, 0x38, 0x18};

static int read8(const AhvSensorBus *bus, uint8_t reg, uint8_t *out)
{
    return bus->read(bus->context, ADDRESS, reg, out, 1);
}

int ahv_mpu6050_probe(const AhvSensorBus *bus, AhvMpu6050Snapshot *out)
{
    if (!bus || !bus->read || !out) return AHV_SENSOR_INVALID;
    AhvMpu6050Snapshot s;
    int err = read8(bus, WHOAMI, &s.identity);
    if (err) return err;
    if (s.identity != 0x68) return AHV_SENSOR_ID;
    if ((err = read8(bus, POWER1, &s.power1)) ||
        (err = read8(bus, POWER2, &s.power2)) ||
        (err = read8(bus, CONFIG, &s.accel_config))) return err;
    *out = s;
    return 0;
}

int ahv_mpu6050_stop(const AhvSensorBus *bus, AhvMpu6050Session *s)
{
    if (!bus || !bus->read || !bus->write || !s || (s->restore_mask & ~7u))
        return AHV_SENSOR_INVALID;
    s->active = 0;
    int first_error = 0;
    for (int i = 2; i >= 0; --i) {
        if (!(s->restore_mask & (1u << i))) continue;
        uint8_t current = 0, verified = 0;
        int err = read8(bus, registers[i], &current);
        if (!err && (current & owned_masks[i]) ==
                    (s->saved[i] & owned_masks[i])) {
            s->restore_mask &= (uint8_t)~(1u << i);
            continue;
        }
        if (!err && (current & owned_masks[i]) !=
                    (s->expected[i] & owned_masks[i])) err = AHV_SENSOR_CONFLICT;
        if (!err) {
            uint8_t restored = (current & (uint8_t)~owned_masks[i]) |
                               (s->saved[i] & owned_masks[i]);
            err = bus->write(bus->context, ADDRESS, registers[i], &restored, 1);
            /* A failed bus write can still have reached the sensor. Readback
             * determines ownership, while preserving the reported error. */
            int check = read8(bus, registers[i], &verified);
            if (!check && (verified & owned_masks[i]) ==
                          (s->saved[i] & owned_masks[i]))
                s->restore_mask &= (uint8_t)~(1u << i);
            else if (!err) err = check ? check : AHV_SENSOR_VERIFY;
        }
        if (err && !first_error) first_error = err;
    }
    s->cleanup_error = first_error;
    return first_error;
}

int ahv_mpu6050_start(const AhvSensorBus *bus, AhvMpu6050Session *s,
                       uint64_t ticks_per_ms)
{
    if (!bus || !bus->read || !bus->write || !bus->counter || !s || !ticks_per_ms ||
        ticks_per_ms > UINT32_MAX) return AHV_SENSOR_INVALID;
    if (s->active || s->restore_mask) return AHV_SENSOR_CONFLICT;
    AhvMpu6050Snapshot before;
    int err = ahv_mpu6050_probe(bus, &before);
    if (err) return err;
    /* Reject reset-in-progress and self-test; their readings are not a
     * normal acceleration stream. Do not reset an unknown prior owner. */
    if ((before.power1 & 0x80) || (before.accel_config & 0xe0))
        return AHV_SENSOR_CONFLICT;
    s->saved[0] = before.power1;
    s->saved[1] = before.power2;
    s->saved[2] = before.accel_config;
    s->cleanup_error = 0;
    for (uint32_t i = 0; i < 3; ++i) {
        s->expected[i] = s->saved[i] & (uint8_t)~owned_masks[i];
        if (s->expected[i] == s->saved[i]) continue;
        uint8_t current = 0;
        err = read8(bus, registers[i], &current);
        if (err) goto fail;
        if ((current & owned_masks[i]) != (s->saved[i] & owned_masks[i])) {
            err = AHV_SENSOR_CONFLICT;
            goto fail;
        }
        uint8_t next = current & (uint8_t)~owned_masks[i];
        s->restore_mask |= (uint8_t)(1u << i);
        err = bus->write(bus->context, ADDRESS, registers[i], &next, 1);
        if (err) goto fail;
        err = read8(bus, registers[i], &current);
        if (err) goto fail;
        if (current & owned_masks[i]) {
            err = AHV_SENSOR_VERIFY;
            goto fail;
        }
    }
    /* Measure from completed wake/configuration, not from an earlier caller
     * timestamp which excludes time spent doing the bus operations. */
    s->started_ticks = bus->counter(bus->context);
    s->ticks_per_ms = ticks_per_ms;
    s->active = 1;
    return 0;
fail:
    (void)ahv_mpu6050_stop(bus, s);
    return err;
}

static int32_t signed16(const uint8_t *p)
{
    uint32_t n = ((uint32_t)p[0] << 8) | p[1];
    return (int32_t)n - (n & 0x8000u ? 0x10000 : 0);
}

int ahv_mpu6050_sample(const AhvSensorBus *bus, const AhvMpu6050Session *s,
                        AhvAcceleration *out)
{
    if (!bus || !bus->read || !bus->counter || !s || !out || !s->active ||
        !s->ticks_per_ms || s->ticks_per_ms > UINT32_MAX)
        return AHV_SENSOR_INVALID;
    if (bus->counter(bus->context) - s->started_ticks < 20u * s->ticks_per_ms)
        return AHV_SENSOR_NOT_READY;
    uint8_t before[3], status = 0, raw[6], after[3];
    int err;
    for (uint32_t i = 0; i < 3; ++i) {
        err = read8(bus, registers[i], &before[i]);
        if (err) return err;
        if ((before[i] & owned_masks[i]) ||
            (i == 0 && (before[i] & 0x80)) ||
            (i == 2 && (before[i] & 0xe0))) return AHV_SENSOR_CONFLICT;
    }
    err = read8(bus, STATUS, &status);
    if (err) return err;
    if (!(status & 1)) return AHV_SENSOR_NOT_READY;
    err = bus->read(bus->context, ADDRESS, ACCEL, raw, sizeof(raw));
    if (err) return err;
    for (uint32_t i = 0; i < 3; ++i) {
        err = read8(bus, registers[i], &after[i]);
        if (err) return err;
        if (after[i] != before[i]) return AHV_SENSOR_CONFLICT;
    }
    /* ±2 g, 16384 LSB/g. Multiplication avoids shifting negative integers. */
    AhvAcceleration sample = {signed16(raw) * 4, signed16(raw + 2) * 4,
                              signed16(raw + 4) * 4, bus->counter(bus->context)};
    *out = sample;
    return 0;
}

int ahv_acceleration_map(const AhvAcceleration *in, const int8_t matrix[9],
                          AhvAcceleration *out)
{
    if (!in || !matrix || !out) return AHV_SENSOR_INVALID;
    const int32_t values[3] = {in->x, in->y, in->z};
    int32_t mapped[3] = {0, 0, 0};
    uint32_t columns = 0;
    for (uint32_t row = 0; row < 3; ++row) {
        uint32_t count = 0;
        for (uint32_t col = 0; col < 3; ++col) {
            int value = matrix[row * 3 + col];
            if (value != 0 && value != 1 && value != -1)
                return AHV_SENSOR_INVALID;
            if (!value) continue;
            if (columns & (1u << col)) return AHV_SENSOR_INVALID;
            if (value == -1 && values[col] == INT32_MIN)
                return AHV_SENSOR_INVALID;
            mapped[row] = value == 1 ? values[col] : -values[col];
            columns |= 1u << col;
            count++;
        }
        if (count != 1) return AHV_SENSOR_INVALID;
    }
    AhvAcceleration result = {mapped[0], mapped[1], mapped[2], in->timestamp_ticks};
    *out = result;
    return 0;
}
