/* SPDX-License-Identifier: MIT */
#ifndef APPLEHV_ACCEL_LIFECYCLE_H
#define APPLEHV_ACCEL_LIFECYCLE_H
#include "mpu6050.h"

typedef struct {
    void *context;
    int (*arm_us)(void *, uint32_t);
    int (*cancel)(void *); /* may fail; pending timer ownership is retained */
    int (*emit)(void *, const AhvAcceleration *);
} AhvAccelCallbacks;

typedef struct {
    AhvSensorBus bus;
    AhvAccelCallbacks callbacks;
    AhvMpu6050Session sensor;
    int8_t axes[9];
    uint64_t ticks_per_ms;
    uint32_t interval_us, samples;
    uint8_t initialized, enabled, timer_pending, shutting_down;
    int cleanup_error;
} AhvAccelLifecycle;

/* Caller serializes init, client property/open/close, poll and shutdown with
 * one workloop gate. Samples are 16.16 g; matrix is a verified signed axis
 * permutation. No wait, fake sample, IRQ setup or userland patch is performed. */
int ahv_accel_init(AhvAccelLifecycle *, const AhvSensorBus *,
                    const AhvAccelCallbacks *, const int8_t axes[9], uint64_t ticks_per_ms);
int ahv_accel_enable(AhvAccelLifecycle *, int enable);
int ahv_accel_set_interval(AhvAccelLifecycle *, uint32_t interval_us);
int ahv_accel_poll(AhvAccelLifecycle *);
int ahv_accel_shutdown(AhvAccelLifecycle *);
#endif
