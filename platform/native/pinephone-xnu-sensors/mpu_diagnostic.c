/* SPDX-License-Identifier: MIT */
/* Original unpublished diagnostic, sharing the tested transport/protocol. */
#include "mpu_diagnostic.h"

static void snapshot_flags(AhvMpuDiagnostic *d)
{
    d->flags=AHV_MPU_DIAG_IDENTIFIED;
    if(d->snapshot.power1&0x60u) d->flags|=AHV_MPU_DIAG_SLEEPING;
    if(d->snapshot.power2&0x38u) d->flags|=AHV_MPU_DIAG_ACCEL_STANDBY;
    if((d->snapshot.power1&0x80u) || (d->snapshot.accel_config&0xf8u))
        d->flags|=AHV_MPU_DIAG_UNSUPPORTED_CONFIG;
}

int ahv_mpu_diag_cleanup(AhvMpuDiagnostic *d)
{
    if(!d) return AHV_SENSOR_INVALID;
    d->phase=AHV_MPU_DIAG_CLOSING;
    d->sensor.active=0;
    int rc=0;
    if(d->sensor.restore_mask && (d->twi.faulted || d->twi.stop_pending))
        rc=ahv_twi1_quiesce(&d->twi);
    AhvSensorBus bus=ahv_twi1_sensor_bus(&d->twi);
    if(!rc && d->sensor.restore_mask) rc=ahv_mpu6050_stop(&bus,&d->sensor);
    if(!rc && d->sensor.restore_mask) rc=AHV_SENSOR_VERIFY;
    if(!rc && d->twi.io.enter) rc=ahv_twi1_stop(&d->twi);
    if(!rc && (d->twi.restore_mask || d->twi.stop_pending)) rc=AHV_SENSOR_VERIFY;
    d->cleanup_error=rc;
    if(!rc) d->phase=AHV_MPU_DIAG_CLOSED;
    return rc;
}

int ahv_mpu_diag_open(AhvMpuDiagnostic *d,const AhvTwi1IO *io,unsigned mode)
{
    if(!d || !io || mode>AHV_MPU_DIAG_TEMPORARY_WAKE) return AHV_SENSOR_INVALID;
    if(d->phase || d->twi.restore_mask || d->sensor.restore_mask)
        return AHV_TWI1_BUSY; /* one diagnostic session per boot */
    d->mode=mode;
    int rc=ahv_twi1_start(&d->twi,io);
    AhvSensorBus bus=ahv_twi1_sensor_bus(&d->twi);
    if(!rc) rc=ahv_mpu6050_probe(&bus,&d->snapshot);
    if(!rc) {
        snapshot_flags(d);
        if(mode==AHV_MPU_DIAG_TEMPORARY_WAKE)
            rc=ahv_mpu6050_start(&bus,&d->sensor,24000);
        else if(d->flags==AHV_MPU_DIAG_IDENTIFIED) {
            d->sensor.active=1;d->sensor.ticks_per_ms=24000;
            d->sensor.started_ticks=bus.counter(bus.context);
        }
    }
    d->operation_error=rc;
    if(rc) (void)ahv_mpu_diag_cleanup(d);
    else d->phase=AHV_MPU_DIAG_OPEN;
    return rc; /* preserve the original operation error, not rollback success */
}

int ahv_mpu_diag_probe(AhvMpuDiagnostic *d,AhvMpu6050Snapshot *out)
{
    if(!d || !out) return AHV_SENSOR_INVALID;
    if(d->phase!=AHV_MPU_DIAG_OPEN) return AHV_SENSOR_NOT_READY;
    AhvSensorBus bus=ahv_twi1_sensor_bus(&d->twi);
    AhvMpu6050Snapshot before;
    int rc=ahv_mpu6050_probe(&bus,&before);
    d->operation_error=rc;
    if(rc) {d->phase=AHV_MPU_DIAG_CLOSING;d->sensor.active=0;}
    if(!rc) {
        d->snapshot=before;snapshot_flags(d);*out=before;
        if(d->mode==AHV_MPU_DIAG_READ_ONLY) {
            int active=d->flags==AHV_MPU_DIAG_IDENTIFIED;
            if(active && !d->sensor.active) {
                d->sensor.ticks_per_ms=24000;
                d->sensor.started_ticks=bus.counter(bus.context);
            }
            d->sensor.active=(uint8_t)active;
        }
    }
    return rc;
}

typedef struct {
    AhvSensorBus bus;
    uint32_t *trace;
} SampleReadTrace;
static int sample_read(void *context,uint8_t address,uint8_t reg,
                       uint8_t *out,uint32_t count)
{
    SampleReadTrace *t=context;
    int rc=t->bus.read(t->bus.context,address,reg,out,count);
    t->trace[0]=reg;t->trace[1]=count;
    t->trace[2]=!rc && count ? out[0] : UINT32_MAX;
    t->trace[3]=(uint32_t)rc;
    return rc;
}
static uint64_t sample_counter(void *context)
{
    SampleReadTrace *t=context;
    return t->bus.counter(t->bus.context);
}

/* Private diagnostic telemetry: last register, read length, first byte (or
 * UINT32_MAX if unavailable), signed read result in a uint32_t slot.
 * This wraps existing reads only; no extra bus or counter operations. */
int ahv_mpu_diag_sample_traced(AhvMpuDiagnostic *d,AhvAcceleration *out,
                               uint32_t trace[4])
{
    if(trace) {
        trace[0]=UINT32_MAX;trace[1]=0;trace[2]=UINT32_MAX;trace[3]=0;
    }
    if(!d || !out) return AHV_SENSOR_INVALID;
    if(d->phase!=AHV_MPU_DIAG_OPEN) return AHV_SENSOR_NOT_READY;
    int rc;
    if(d->mode==AHV_MPU_DIAG_READ_ONLY &&
       (d->flags&(AHV_MPU_DIAG_SLEEPING|AHV_MPU_DIAG_ACCEL_STANDBY)))
        rc=AHV_SENSOR_NOT_READY;
    else if(d->mode==AHV_MPU_DIAG_READ_ONLY &&
       (d->flags&AHV_MPU_DIAG_UNSUPPORTED_CONFIG)) rc=AHV_SENSOR_CONFLICT;
    else if(!d->sensor.active) rc=AHV_SENSOR_NOT_READY;
    else {
        AhvSensorBus bus=ahv_twi1_sensor_bus(&d->twi);
        SampleReadTrace reads={bus,trace};
        if(trace) {
            bus.context=&reads;bus.read=sample_read;bus.counter=sample_counter;
        }
        rc=ahv_mpu6050_sample(&bus,&d->sensor,out);
    }
    d->operation_error=rc;
    if(!rc) ++d->samples;
    else if(rc!=AHV_SENSOR_NOT_READY) {
        d->phase=AHV_MPU_DIAG_CLOSING;d->sensor.active=0;
    }
    return rc;
}
int ahv_mpu_diag_sample(AhvMpuDiagnostic *d,AhvAcceleration *out)
{ return ahv_mpu_diag_sample_traced(d,out,0); }
