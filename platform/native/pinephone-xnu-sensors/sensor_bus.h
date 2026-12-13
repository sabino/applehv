/* SPDX-License-Identifier: MIT */
#ifndef AHV_SENSOR_BUS_H
#define AHV_SENSOR_BUS_H
#include <stdint.h>

/* A caller-owned, serialized register bus. Zero means every requested byte
 * completed; errors must retain the real NACK/timeout status. The native TWI1
 * backend must bound each operation and must not share touch's TWI0 state. */
typedef struct {
    void *context;
    int (*read)(void *, uint8_t address, uint8_t reg, uint8_t *, uint32_t);
    int (*write)(void *, uint8_t address, uint8_t reg, const uint8_t *, uint32_t);
    uint64_t (*counter)(void *); /* monotonic; required for MPU sessions */
} AhvSensorBus;

enum {
    AHV_SENSOR_INVALID = -1,
    AHV_SENSOR_ID = -2,
    AHV_SENSOR_NOT_READY = -3,
    AHV_SENSOR_CONFLICT = -4,
    AHV_SENSOR_VERIFY = -5,
};
#endif
