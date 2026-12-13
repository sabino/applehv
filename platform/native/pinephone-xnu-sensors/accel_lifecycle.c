/* SPDX-License-Identifier: MIT */
#include "accel_lifecycle.h"

static int cancel(AhvAccelLifecycle *s)
{
    if(!s->timer_pending) return 0;
    int rc=s->callbacks.cancel(s->callbacks.context);
    if(!rc) s->timer_pending=0;
    return rc;
}
static int halt(AhvAccelLifecycle *s)
{
    s->enabled=0; /* even an uncancelled callback cannot sample or emit */
    int rc=cancel(s);
    int sensor_rc=s->sensor.restore_mask ? ahv_mpu6050_stop(&s->bus,&s->sensor) : 0;
    s->cleanup_error=rc?rc:sensor_rc;
    return s->cleanup_error;
}
static int arm(AhvAccelLifecycle *s)
{
    s->timer_pending=1; /* before an ambiguously failed enqueue */
    int rc=s->callbacks.arm_us(s->callbacks.context,s->interval_us);
    if(rc) (void)halt(s);
    return rc;
}

int ahv_accel_init(AhvAccelLifecycle *s, const AhvSensorBus *bus,
                    const AhvAccelCallbacks *callbacks, const int8_t axes[9],
                    uint64_t ticks_per_ms)
{
    if(!s || !bus || !bus->counter || !callbacks || !callbacks->arm_us ||
       !callbacks->cancel || !callbacks->emit || !axes || !ticks_per_ms ||
       ticks_per_ms>UINT32_MAX || s->initialized || s->sensor.restore_mask ||
       s->timer_pending) return AHV_SENSOR_INVALID;
    AhvAcceleration zero={0},out;
    int rc=ahv_acceleration_map(&zero,axes,&out);
    if(rc) return rc;
    AhvMpu6050Snapshot snapshot;
    rc=ahv_mpu6050_probe(bus,&snapshot);
    if(rc) return rc; /* absent/wrong identity: no target writes */
    s->bus=*bus;s->callbacks=*callbacks;s->ticks_per_ms=ticks_per_ms;
    for(unsigned i=0;i<9;++i) s->axes[i]=axes[i];
    s->interval_us=0;s->samples=0;s->enabled=0;s->shutting_down=0;
    s->cleanup_error=0;s->initialized=1;
    return 0;
}

int ahv_accel_enable(AhvAccelLifecycle *s, int enable)
{
    if(!s || !s->initialized || (enable!=0 && enable!=1)) return AHV_SENSOR_INVALID;
    if(!enable) return halt(s);
    if(s->shutting_down) return AHV_SENSOR_NOT_READY;
    if(s->enabled) return 0;
    if(s->sensor.restore_mask || s->timer_pending) {
        int rc=halt(s);
        if(rc) return rc;
    }
    int rc=ahv_mpu6050_start(&s->bus,&s->sensor,s->ticks_per_ms);
    if(rc) { s->cleanup_error=s->sensor.cleanup_error; return rc; }
    s->enabled=1;
    return s->interval_us ? arm(s) : 0;
}

int ahv_accel_set_interval(AhvAccelLifecycle *s, uint32_t interval_us)
{
    if(!s || !s->initialized) return AHV_SENSOR_INVALID;
    if(s->shutting_down) return AHV_SENSOR_NOT_READY;
    /* Stock client unit is microseconds, with a 10 ms minimum. Keep the
     * interval within signed 32-bit stock timer/property representations. */
    if(interval_us>INT32_MAX) return AHV_SENSOR_INVALID;
    if(interval_us && interval_us<10000u) interval_us=10000u;
    s->interval_us=interval_us;
    if(!interval_us) return halt(s);
    if(!s->enabled) return ahv_accel_enable(s,1);
    int rc=cancel(s);
    if(rc) { (void)halt(s); return rc; }
    return arm(s);
}

int ahv_accel_poll(AhvAccelLifecycle *s)
{
    if(!s || !s->initialized) return AHV_SENSOR_INVALID;
    s->timer_pending=0; /* this callback consumes its enqueue */
    if(!s->enabled || !s->interval_us || s->shutting_down)
        return AHV_SENSOR_NOT_READY;
    AhvAcceleration raw,mapped;
    int rc=ahv_mpu6050_sample(&s->bus,&s->sensor,&raw);
    if(!rc) rc=ahv_acceleration_map(&raw,s->axes,&mapped);
    if(!rc) rc=s->callbacks.emit(s->callbacks.context,&mapped);
    if(rc && rc!=AHV_SENSOR_NOT_READY) { (void)halt(s); return rc; }
    if(!rc) ++s->samples;
    int timer_rc=arm(s);
    return timer_rc?timer_rc:rc;
}

int ahv_accel_shutdown(AhvAccelLifecycle *s)
{
    if(!s || !s->initialized) return AHV_SENSOR_INVALID;
    s->shutting_down=1;s->interval_us=0;
    return halt(s); /* repeatable; no object/clock release while cleanup fails */
}
