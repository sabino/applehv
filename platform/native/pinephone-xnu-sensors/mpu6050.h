/* SPDX-License-Identifier: MIT */
#ifndef AHV_MPU6050_H
#define AHV_MPU6050_H
#include "sensor_bus.h"

typedef struct {
    uint8_t identity, power1, power2, accel_config;
} AhvMpu6050Snapshot;

typedef struct {
    uint8_t saved[3], expected[3], restore_mask, active;
    uint64_t started_ticks, ticks_per_ms;
    int cleanup_error;
} AhvMpu6050Session;

typedef struct {
    int32_t x, y, z; /* signed 16.16 g in sensor axes */
    uint64_t timestamp_ticks;
} AhvAcceleration;

/* Identity/configuration reads only; outputs remain unchanged on failure. */
int ahv_mpu6050_probe(const AhvSensorBus *, AhvMpu6050Snapshot *);
/* Zero-initialize a session. Own only SLEEP/CYCLE, accel standby and range
 * fields. No reset, gyro/FIFO/IRQ configuration or regulator writes. */
int ahv_mpu6050_start(const AhvSensorBus *, AhvMpu6050Session *,
                       uint64_t ticks_per_ms);
int ahv_mpu6050_sample(const AhvSensorBus *, const AhvMpu6050Session *,
                        AhvAcceleration *);
/* Stops sampling before rollback. Retain failed restore bits for retry. */
int ahv_mpu6050_stop(const AhvSensorBus *, AhvMpu6050Session *);
/* Signed permutation only. The board mount map and the Apple coordinate
 * convention are separate facts; hardware must validate the latter. */
int ahv_acceleration_map(const AhvAcceleration *, const int8_t matrix[9],
                          AhvAcceleration *);
#endif
