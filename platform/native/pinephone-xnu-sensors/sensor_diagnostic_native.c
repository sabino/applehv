/* SPDX-License-Identifier: MIT */
/* Original standalone unpublished sensor diagnostic. No Apple calls/text. */
#include "sensor_diagnostic_native.h"
#include "sensor_abi.h"
#include <stddef.h>

_Static_assert(sizeof(AhvSensorDiagnosticReport)==72,"Diagnostic ABI size");
_Static_assert(sizeof(AhvAcceleration)==24,"Acceleration ABI size");
_Static_assert(offsetof(AhvAcceleration,timestamp_ticks)==16,"Counter ABI offset");
static AhvMpuDiagnostic diagnostic;
/* Private telemetry helper; the public 72-byte report ABI is unchanged. */
int ahv_mpu_diag_sample_traced(AhvMpuDiagnostic *,AhvAcceleration *,uint32_t[4]);
static volatile uint32_t *regions[3];
static AhvSensorPrint print;
static uint8_t busy,closing,attempted;
enum { PREFLIGHT_COUNTER=1,PREFLIGHT_GUARDS,MAP_CCU,MAP_TWI,MPU_OPEN };
static uint32_t open_stage;

static uint32_t enter(void *context)
{
    uint32_t psr;(void)context;
    __asm__ volatile("mrs %0, cpsr\n\tcpsid i" : "=r"(psr) :: "memory");return psr;
}
static void leave(void *context,uint32_t psr)
{
    (void)context;
    __asm__ volatile("dsb sy\n\tmsr cpsr_c, %0" :: "r"(psr) : "memory");
}
static int claim(int cleanup)
{
    uint32_t mpidr;__asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    if(mpidr&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t psr=enter(0);
    if(cleanup) closing=1;
    int rc=(psr&0x80u)?AHV_SENSOR_CONFLICT:
        (busy || (!cleanup && closing))?AHV_TWI1_BUSY:0;
    if(!rc) busy=1;
    leave(0,psr);return rc;
}
static void unclaim(void)
{ uint32_t psr=enter(0);busy=0;leave(0,psr); }
static uint64_t counter(void *context)
{
    uint32_t lo,hi;(void)context;
    __asm__ volatile("mrrc p15, 0, %0, %1, c14" : "=r"(lo),"=r"(hi));
    return ((uint64_t)hi<<32)|lo;
}
static int read_io(void *context,unsigned region,uint32_t offset,uint32_t *out)
{
    (void)context;
    if(region>2 || !regions[region] || offset>=0x400 || (offset&3))
        return AHV_SENSOR_INVALID;
    *out=regions[region][offset/4];return 0;
}
static int write_io(void *context,unsigned region,uint32_t offset,uint32_t value)
{
    (void)context;
    if(region>2 || !regions[region] || offset>=0x400 || (offset&3))
        return AHV_SENSOR_INVALID;
    regions[region][offset/4]=value;__asm__ volatile("dsb sy" ::: "memory");return 0;
}
static uint32_t crc(const volatile uint8_t *p,uint32_t count)
{
    uint32_t value=~0u;
    for(uint32_t i=0;i<count;++i) {
        value^=p[i];
        for(unsigned b=0;b<8;++b) value=(value>>1)^((0u-(value&1u))&0xedb88320u);
    }
    return ~value;
}
static int guards(void)
{
    /* No Apple calls or kext loading: guard only immutable main-kernel code.
     * In particular, never dereference a pre-constructor gMetaClass object. */
    for(unsigned i=0;i<sizeof(sensor_diagnostic_guards)/sizeof(sensor_diagnostic_guards[0]);++i) {
        uint32_t got=crc((const volatile uint8_t *)(uintptr_t)sensor_diagnostic_guards[i].address,
                         sensor_diagnostic_guards[i].bytes);
        if(got!=sensor_diagnostic_guards[i].crc32) {
            print("AHV_MPU_DIAG_GUARD i=%u va=%08x bytes=%u got=%08x expected=%08x\n",i,
                sensor_diagnostic_guards[i].address,sensor_diagnostic_guards[i].bytes,
                got,sensor_diagnostic_guards[i].crc32);
            return 0;
        }
    }
    return 1;
}
static volatile uint32_t *map_page(AhvSensorMapIO mapper,AhvSensorMapDevice device,
                                   uint32_t physical)
{
    AhvSensorMapping mapped;
    int rc=ahv_sensor_map_page(mapper,device,physical,&mapped);
    print("AHV_MPU_DIAG_MAP pa=%08x va=%08x end=%08x expected=%08x rc=%d\n",physical,
        (uint32_t)mapped.address,(uint32_t)mapped.device_end,
        mapped.address ? (uint32_t)(mapped.address+4096u) : 0,rc);
    return rc ? 0 : (volatile uint32_t *)mapped.address;
}
int ahv_sensor_diag_open(AhvSensorMapIO mapper,AhvSensorMapDevice device,
                         AhvSensorPrint logger,uint32_t mode)
{
    if(!mapper || !device || !logger || mode>AHV_MPU_DIAG_TEMPORARY_WAKE)
        return AHV_SENSOR_INVALID;
    int rc=claim(0);if(rc) return rc;
    if(attempted) {unclaim();return AHV_TWI1_BUSY;}
    attempted=1;print=logger;
    uint32_t hz;__asm__ volatile("mrc p15, 0, %0, c14, c0, 0" : "=r"(hz));
    open_stage=PREFLIGHT_COUNTER;
    if(hz!=24000000u) {rc=AHV_SENSOR_CONFLICT;goto failed;}
    open_stage=PREFLIGHT_GUARDS;
    if(!guards()) {rc=AHV_SENSOR_CONFLICT;goto failed;}
    open_stage=MAP_CCU;
    regions[AHV_TWI1_CCU]=map_page(mapper,device,0x01c20000);
    if(!regions[0]) {rc=AHV_SENSOR_NOT_READY;goto failed;}
    regions[AHV_TWI1_PIO]=regions[0]+0x800/4;
    open_stage=MAP_TWI;
    regions[AHV_TWI1_CONTROLLER]=map_page(mapper,device,0x01c2b000);
    if(!regions[2]) {rc=AHV_SENSOR_NOT_READY;goto failed;}
    AhvTwi1IO io={0,read_io,write_io,counter,enter,leave,120000};
    open_stage=MPU_OPEN;
    rc=ahv_mpu_diag_open(&diagnostic,&io,mode);
    goto done;
failed:
    diagnostic.mode=mode;diagnostic.operation_error=rc;
    (void)ahv_mpu_diag_cleanup(&diagnostic);
done:
    if(rc) closing=1;
    print("AHV_MPU_DIAG_STAGE step=%u hz=%u twi=%u/%02x/%02x saved=%08x/%08x/%08x/%08x/%08x\n",
        open_stage,hz,diagnostic.twi.stage,diagnostic.twi.status,diagnostic.twi.control,
        diagnostic.twi.saved[0],diagnostic.twi.saved[1],diagnostic.twi.saved[2],
        diagnostic.twi.saved[3],diagnostic.twi.saved[4]);
    print("AHV_MPU_DIAG_OPEN mode=%u rc=%d cleanup=%d flags=%u id=%02x p1=%02x p2=%02x cfg=%02x M=%u T=%u\n",
          mode,rc,diagnostic.cleanup_error,diagnostic.flags,
          diagnostic.snapshot.identity,diagnostic.snapshot.power1,
          diagnostic.snapshot.power2,diagnostic.snapshot.accel_config,
          diagnostic.sensor.restore_mask,diagnostic.twi.restore_mask);
    unclaim();return rc;
}
int ahv_sensor_diag_probe(AhvMpu6050Snapshot *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    int rc=claim(0);if(rc) return rc;
    rc=ahv_mpu_diag_probe(&diagnostic,out);
    if(print) print("AHV_MPU_DIAG_PROBE rc=%d flags=%u id=%02x p1=%02x p2=%02x cfg=%02x\n",
        rc,diagnostic.flags,diagnostic.snapshot.identity,diagnostic.snapshot.power1,
        diagnostic.snapshot.power2,diagnostic.snapshot.accel_config);
    unclaim();return rc;
}
int ahv_sensor_diag_sample(AhvAcceleration *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    int rc=claim(0);if(rc) return rc;
    uint32_t trace[4];
    rc=ahv_mpu_diag_sample_traced(&diagnostic,out,trace);
    if(print) {
        if(!rc) print("AHV_MPU_DIAG_SAMPLE n=%u X=%d Y=%d Z=%d ticks=%08x:%08x\n",
            diagnostic.samples,out->x,out->y,out->z,
            (uint32_t)(out->timestamp_ticks>>32),(uint32_t)out->timestamp_ticks);
        else print("AHV_MPU_DIAG_SAMPLE rc=%d cleanup=%d M=%u T=%u phase=%u active=%u twi=%u/%02x/%02x busrc=%d buscleanup=%d reg=%08x len=%u value=%08x readrc=%d\n",rc,
            diagnostic.cleanup_error,diagnostic.sensor.restore_mask,diagnostic.twi.restore_mask,
            diagnostic.phase,diagnostic.sensor.active,diagnostic.twi.stage,
            diagnostic.twi.status,diagnostic.twi.control,(int32_t)diagnostic.twi.last_error,
            diagnostic.twi.cleanup_error,trace[0],trace[1],trace[2],(int32_t)trace[3]);
    }
    unclaim();return rc;
}
int ahv_sensor_diag_report(AhvSensorDiagnosticReport *out)
{
    if(!out) return AHV_SENSOR_INVALID;
    uint32_t mpidr;__asm__ volatile("mrc p15, 0, %0, c0, c0, 5" : "=r"(mpidr));
    if(mpidr&0xffffffu) return AHV_SENSOR_CONFLICT;
    uint32_t psr=enter(0);
    if(busy) {leave(0,psr);return AHV_TWI1_BUSY;}
    AhvSensorDiagnosticReport r={1,diagnostic.mode,diagnostic.phase,
        diagnostic.flags,diagnostic.samples,diagnostic.sensor.restore_mask,
        diagnostic.twi.restore_mask,diagnostic.operation_error,diagnostic.cleanup_error,
        (int32_t)diagnostic.twi.last_error,diagnostic.twi.cleanup_error,
        diagnostic.twi.stage,diagnostic.twi.status,diagnostic.twi.control,
        diagnostic.twi.stop_pending,{diagnostic.snapshot.identity,diagnostic.snapshot.power1,
        diagnostic.snapshot.power2,diagnostic.snapshot.accel_config},{0},{0},{0}};
    for(unsigned i=0;i<3;++i) {
        r.saved[i]=diagnostic.sensor.saved[i];r.expected[i]=diagnostic.sensor.expected[i];
    }
    *out=r;leave(0,psr);return 0;
}
int ahv_sensor_diag_cleanup(void)
{
    int rc=claim(1);if(rc) return rc;
    rc=ahv_mpu_diag_cleanup(&diagnostic);
    if(print) print("AHV_MPU_DIAG_CLEANUP rc=%d M=%u T=%u STOP=%u last=%d\n",rc,
        diagnostic.sensor.restore_mask,diagnostic.twi.restore_mask,
        diagnostic.twi.stop_pending,diagnostic.operation_error);
    unclaim();return rc;
}
