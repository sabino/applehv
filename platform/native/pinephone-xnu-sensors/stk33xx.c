/* SPDX-License-Identifier: MIT */
/* Original raw protocol, using the pinned STK3310 Linux register/chip-ID facts
 * cited in docs/drafts/7e18-sensors-coverage.md. No Linux implementation code. */
#include "stk33xx.h"

static int supported(uint8_t id)
{
    switch (id) {
    case 0x31: case 0x13: case 0x1d: case 0x15:
    case 0x1e: case 0x12: case 0x51: return 1;
    default: return 0;
    }
}

int ahv_stk33xx_read(const AhvSensorBus *bus, AhvStk33xxSample *out)
{
    if (!bus || !bus->read || !out) return AHV_SENSOR_INVALID;
    uint8_t id = 0, config[3], verified[3], raw[5];
    int err = bus->read(bus->context, 0x48, 0x3e, &id, 1);
    if (err) return err;
    if (!supported(id)) return AHV_SENSOR_ID;
    err = bus->read(bus->context, 0x48, 0x00, config, sizeof(config));
    if (err) return err;
    if (!(config[0] & 3)) return AHV_SENSOR_NOT_READY;
    /* FLAG, PS big-endian count, ALS big-endian count. Disabled channels
     * remain explicitly invalid; none of these counts is a calibrated lux. */
    err = bus->read(bus->context, 0x48, 0x10, raw, sizeof(raw));
    if (err) return err;
    err = bus->read(bus->context, 0x48, 0x00, verified, sizeof(verified));
    if (err) return err;
    for (uint32_t i = 0; i < sizeof(config); ++i)
        if (verified[i] != config[i]) return AHV_SENSOR_CONFLICT;
    AhvStk33xxSample result = {
        (uint16_t)(((uint16_t)raw[3] << 8) | raw[4]),
        (uint16_t)(((uint16_t)raw[1] << 8) | raw[2]), id,
        (uint8_t)(config[0] & 3), raw[0],
        (uint8_t)((config[2] >> 4) & 3), (uint8_t)(config[2] & 15),
        (uint8_t)((config[1] >> 4) & 3), (uint8_t)(config[1] & 15)
    };
    *out = result;
    return 0;
}
