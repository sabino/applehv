/* SPDX-License-Identifier: MIT */
#ifndef AHV_STK33XX_H
#define AHV_STK33XX_H
#include "sensor_bus.h"

typedef struct {
    uint16_t ambient_counts, proximity_counts;
    uint8_t identity, enabled_channels, flag;
    uint8_t ambient_gain, ambient_integration;
    uint8_t proximity_gain, proximity_integration;
} AhvStk33xxSample;

/* Read-only raw snapshot. No lux calibration, near/far threshold policy,
 * mode/LED programming, interrupt acknowledgement or HID event publication. */
int ahv_stk33xx_read(const AhvSensorBus *, AhvStk33xxSample *);
#endif
