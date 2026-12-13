/* SPDX-License-Identifier: MIT */
/* Native wrapper composition with original synthetic MMIO and diagnostic.
 * Fake CPU/IRQ/counter primitives replace assembly only for this host test. */
#define main original_diag_fixture_unused_main
#include "sensor_diagnostic_test.c"
#undef main
#include "sensor_poll_native.h"

static Model model;
static AhvMpuDiagnostic diag;
static uint32_t host_cpu,host_psr,host_hz=24000000;
static unsigned guard_depth,guard_enters,guard_leaves,opens,samples,cleanups;
static unsigned stop_during_sample,report_during_sample;
uint32_t ahv_sensor_poll_test_mpidr(void) {return host_cpu;}
uint32_t ahv_sensor_poll_test_psr(void) {return host_psr;}
uint32_t ahv_sensor_poll_test_hz(void) {return host_hz;}
uint64_t ahv_sensor_poll_test_counter(void) {return model.ticks;}
uint32_t ahv_sensor_poll_test_enter(void)
{
    assert(!guard_depth);guard_depth=1;++guard_enters;
    uint32_t token=host_psr;host_psr|=0x80;return token;
}
void ahv_sensor_poll_test_leave(uint32_t token)
{assert(guard_depth==1);guard_depth=0;++guard_leaves;host_psr=token;}
static uintptr_t map(uintptr_t address,uint32_t bytes)
{(void)address;(void)bytes;return 0;}
static uintptr_t device(uintptr_t va,uintptr_t pa,uintptr_t end,uint32_t flags)
{(void)va;(void)pa;(void)end;(void)flags;return 0;}
static void log_message(const char *format,...) {(void)format;}
int ahv_sensor_diag_open(AhvSensorMapIO mapper,AhvSensorMapDevice mapped,
                         AhvSensorPrint logger,uint32_t mode)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);
    assert(mapper==map && mapped==device && logger==log_message);++opens;
    AhvTwi1IO ops=io(&model);return ahv_mpu_diag_open(&diag,&ops,mode);
}
int ahv_sensor_diag_sample(AhvAcceleration *out)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);++samples;
    if(report_during_sample) {
        AhvSensorPollReport report;memset(&report,0xa5,sizeof(report));
        AhvSensorPollReport before=report;
        assert(ahv_sensor_poll_report(&report)==AHV_TWI1_BUSY);
        assert(!memcmp(&report,&before,sizeof(report)));
    }
    if(stop_during_sample) assert(ahv_sensor_poll_stop()==AHV_TWI1_BUSY);
    return ahv_mpu_diag_sample(&diag,out);
}
int ahv_sensor_diag_cleanup(void)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);++cleanups;
    return ahv_mpu_diag_cleanup(&diag);
}
int ahv_sensor_diag_report(AhvSensorDiagnosticReport *out)
{
    assert(!guard_depth && !host_cpu);
    memset(out,0,sizeof(*out));out->abi_version=1;out->mode=diag.mode;
    out->phase=diag.phase;out->flags=diag.flags;out->samples=diag.samples;
    out->mpu_pending=diag.sensor.restore_mask;out->twi_pending=diag.twi.restore_mask;
    out->operation_error=diag.operation_error;out->cleanup_error=diag.cleanup_error;
    out->twi_last_error=(int32_t)diag.twi.last_error;
    out->twi_cleanup_error=diag.twi.cleanup_error;out->stop_pending=diag.twi.stop_pending;
    out->twi_stage=diag.twi.stage;out->twi_status=diag.twi.status;
    out->twi_control=diag.twi.control;
    out->snapshot[0]=diag.snapshot.identity;out->snapshot[1]=diag.snapshot.power1;
    out->snapshot[2]=diag.snapshot.power2;out->snapshot[3]=diag.snapshot.accel_config;
    return 0;
}
static AhvSensorPollReport state(void)
{AhvSensorPollReport r;assert(ahv_sensor_poll_report(&r)==0 && r.abi_version==1);return r;}
static void ready_tick(void) {model.ticks+=AHV_DIAG_POLL_PERIOD_TICKS;}
static void initialize(void)
{
    init(&model,&diag);model.regs[1][0xfc/4]=0x77777722;
    model.mpu[0x6c]=0x3f;model.mpu[0x1c]=0;
}
static void check_idle_guards(void)
{
    AhvSensorPollReport r=state();assert(!r.selected && !r.owned && !r.attempts);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration before=out;
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && !opens && !samples);
    assert(!memcmp(&out,&before,sizeof(out)));
    host_cpu=1;
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_SENSOR_CONFLICT);
    memset(&r,0xa5,sizeof(r));AhvSensorPollReport original=r;
    assert(ahv_sensor_poll_report(&r)==AHV_SENSOR_CONFLICT && !memcmp(&r,&original,sizeof(r)));
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_CONFLICT);
    assert(ahv_sensor_poll_stop()==AHV_SENSOR_CONFLICT);
    host_cpu=0;host_psr=0x80;
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_SENSOR_CONFLICT);
    r=state();assert(!r.selected && r.entry_error==AHV_SENSOR_CONFLICT);
    host_psr=0;
    assert(ahv_sensor_poll_start(map,device,log_message,2)==AHV_SENSOR_INVALID && !opens);
    assert(ahv_sensor_poll_stop()==0 && !cleanups);
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_TWI1_BUSY);
}
static void check_stream(void)
{
    assert(ahv_sensor_poll_start(map,device,log_message,1)==0 && opens==1);
    AhvSensorPollReport r=state();assert(r.selected && r.mode==1 && r.owned);
    assert(r.phase==AHV_DIAG_POLL_RUNNING && r.diagnostic.snapshot[0]==0x68);
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration before=out;
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && !samples);
    ready_tick();raw_axis(&model,2,16384);
    assert(ahv_sensor_poll_tick(&out)==0 && out.z==65536);
    before=out;model.mpu[0x3a]=0;ready_tick();
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && !memcmp(&out,&before,sizeof(out)));
    r=state();assert(r.samples==1 && r.not_ready==1 && r.owned && !r.stop_requested);
    model.mpu[0x3a]=1;ready_tick();raw_axis(&model,2,-16384);
    assert(ahv_sensor_poll_tick(&out)==0 && out.z==-65536);
    host_psr=0x80;r=state();assert(r.samples==2);host_psr=0;
    assert(ahv_sensor_poll_stop()==0 && !diag.sensor.restore_mask && !diag.twi.restore_mask);
    r=state();assert(!r.owned && r.stop_requested && r.phase==AHV_DIAG_POLL_CLOSED);
    assert(r.diagnostic.phase==AHV_MPU_DIAG_CLOSED && !r.cleanup_error && !r.entry_error);
    assert(model.regs[1][0xfc/4]==0x77777722 && model.mpu[0x6b]==0x48 && model.mpu[0x6c]==0x3f);
    unsigned old=samples;ready_tick();
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && samples==old);
    assert(ahv_sensor_poll_stop()==0 && cleanups==1);
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_TWI1_BUSY && opens==1);
}
static void check_foreign_owner(void)
{
    assert(ahv_sensor_diag_open(map,device,log_message,1)==0);
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_SENSOR_CONFLICT && opens==1);
    assert(ahv_sensor_poll_stop()==AHV_SENSOR_CONFLICT && !cleanups && diag.twi.restore_mask);
    AhvSensorPollReport r=state();assert(!r.owned && r.diagnostic.twi_pending &&
                                        r.entry_error==AHV_SENSOR_CONFLICT);
    assert(ahv_sensor_diag_cleanup()==0);
    assert(ahv_sensor_poll_stop()==0 && cleanups==1);
}
static void check_clock(void)
{
    host_hz=25000000;
    assert(ahv_sensor_poll_start(map,device,log_message,1)==AHV_SENSOR_CONFLICT && !opens);
    AhvSensorPollReport r=state();assert(r.selected && !r.owned && r.entry_error==-4);
    assert(!diag.twi.restore_mask && !model.mpu_writes);
    assert(ahv_sensor_poll_stop()==0 && !cleanups);
}
static void check_busy_stop(void)
{
    assert(ahv_sensor_poll_start(map,device,log_message,1)==0);
    ready_tick();raw_axis(&model,2,16384);stop_during_sample=1;report_during_sample=1;
    AhvAcceleration out;memset(&out,0xa5,sizeof(out));AhvAcceleration before=out;
    assert(ahv_sensor_poll_tick(&out)==AHV_TWI1_BUSY && !memcmp(&out,&before,sizeof(out)));
    AhvSensorPollReport r=state();assert(r.stop_requested && r.owned &&
                                        r.phase==AHV_DIAG_POLL_STOPPING);
    ready_tick();assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && samples==1);
    assert(ahv_sensor_poll_stop()==0 && !state().owned);
}
static void check_fault_cleanup(void)
{
    assert(ahv_sensor_poll_start(map,device,log_message,1)==0);
    ready_tick();model.hold_stop=1;AhvAcceleration out;
    memset(&out,0xa5,sizeof(out));AhvAcceleration before=out;
    assert(ahv_sensor_poll_tick(&out)==AHV_TWI1_TIMEOUT && !memcmp(&out,&before,sizeof(out)));
    assert(ahv_sensor_poll_stop()==AHV_TWI1_TIMEOUT && state().owned);
    model.hold_stop=0;model.persistent_write_error=-83;
    assert(ahv_sensor_poll_stop()==-83 && state().owned);
    model.persistent_write_error=0;
    assert(ahv_sensor_poll_stop()==0 && !state().owned);
    assert(state().operation_error==AHV_TWI1_TIMEOUT);
}
static void check_irq_stop(void)
{
    assert(ahv_sensor_poll_start(map,device,log_message,1)==0);
    host_psr=0x80;assert(ahv_sensor_poll_stop()==AHV_SENSOR_CONFLICT && !cleanups);
    AhvSensorPollReport r=state();assert(r.stop_requested && r.owned && r.entry_error==-4);
    host_psr=0;AhvAcceleration out;ready_tick();
    assert(ahv_sensor_poll_tick(&out)==AHV_SENSOR_NOT_READY && !samples);
    assert(ahv_sensor_poll_stop()==0 && !state().owned);
}
int main(int argc,char **argv)
{
    assert(argc==2);initialize();
    if(!strcmp(argv[1],"idle")) check_idle_guards();
    else if(!strcmp(argv[1],"stream")) check_stream();
    else if(!strcmp(argv[1],"foreign")) check_foreign_owner();
    else if(!strcmp(argv[1],"clock")) check_clock();
    else if(!strcmp(argv[1],"busy")) check_busy_stop();
    else if(!strcmp(argv[1],"fault")) check_fault_cleanup();
    else if(!strcmp(argv[1],"irq")) check_irq_stop();
    else assert(0);
    assert(!guard_depth && guard_enters==guard_leaves && !model.depth && model.enters==model.leaves);
    puts("SYNTHETIC_SENSOR_POLL_NATIVE_PASS");return 0;
}
