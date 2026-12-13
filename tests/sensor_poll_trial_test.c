/* SPDX-License-Identifier: MIT */
/* Original finite adapter, composed with the actual poll/MPU/TWI lifecycle
 * on synthetic MMIO. No phone, Apple code or callback scheduler is used. */
#define main original_diag_fixture_unused_main
#include "sensor_diagnostic_test.c"
#undef main
#include "trial_poll.h"
#include <stdarg.h>

static Model model;
static AhvMpuDiagnostic diag;
static uint32_t host_cpu,host_psr,host_hz=24000000;
static unsigned guard_depth,guard_enters,guard_leaves,opens,samples,cleanups;
static unsigned stop_in_open,stop_in_sample,stop_in_start_log,report_in_sample;
static unsigned start_logs,limit_logs;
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
uint32_t ahv_sensor_trial_test_mpidr(void) {return host_cpu;}
uint32_t ahv_sensor_trial_test_psr(void) {return host_psr;}
uint32_t ahv_sensor_trial_test_enter(void) {return ahv_sensor_poll_test_enter();}
void ahv_sensor_trial_test_leave(uint32_t token) {ahv_sensor_poll_test_leave(token);}
static uintptr_t map(uintptr_t address,uint32_t bytes)
{(void)address;(void)bytes;return 0;}
static uintptr_t device(uintptr_t va,uintptr_t pa,uintptr_t end,uint32_t flags)
{(void)va;(void)pa;(void)end;(void)flags;return 0;}
static void log_message(const char *format,...)
{
    assert(!guard_depth && !(host_psr&0x80));
    va_list args;va_start(args,format);
    if(strstr(format,"TRIAL_START")) {
        ++start_logs;assert(va_arg(args,unsigned)<=1);assert(va_arg(args,unsigned)>0);
        (void)va_arg(args,int);
        if(stop_in_start_log) assert(ahv_sensor_trial_stop()==AHV_TWI1_BUSY);
    } else {
        assert(strstr(format,"TRIAL_LIMIT"));++limit_logs;
        (void)va_arg(args,unsigned);(void)va_arg(args,unsigned);(void)va_arg(args,unsigned);
        (void)va_arg(args,int);
    }
    va_end(args);
}
int ahv_sensor_diag_open(AhvSensorMapIO mapper,AhvSensorMapDevice mapped,
                         AhvSensorPrint logger,uint32_t mode)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);
    assert(mapper==map && mapped==device && logger==log_message);++opens;
    if(stop_in_open) assert(ahv_sensor_trial_stop()==AHV_TWI1_BUSY);
    AhvTwi1IO ops=io(&model);return ahv_mpu_diag_open(&diag,&ops,mode);
}
int ahv_sensor_diag_sample(AhvAcceleration *out)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);++samples;
    if(report_in_sample) {
        AhvSensorTrialReport r;memset(&r,0xa5,sizeof(r));AhvSensorTrialReport before=r;
        assert(ahv_sensor_trial_report(&r)==AHV_TWI1_BUSY);
        assert(!memcmp(&r,&before,sizeof(r)));
        assert(ahv_sensor_trial_tick()==AHV_TWI1_BUSY);
    }
    if(stop_in_sample) assert(ahv_sensor_trial_stop()==AHV_TWI1_BUSY);
    return ahv_mpu_diag_sample(&diag,out);
}
int ahv_sensor_diag_cleanup(void)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);++cleanups;
    return ahv_mpu_diag_cleanup(&diag);
}
int ahv_sensor_diag_report(AhvSensorDiagnosticReport *out)
{
    assert(!guard_depth && !host_cpu);memset(out,0,sizeof(*out));
    out->abi_version=1;out->mode=diag.mode;out->phase=diag.phase;
    out->flags=diag.flags;out->samples=diag.samples;
    out->mpu_pending=diag.sensor.restore_mask;out->twi_pending=diag.twi.restore_mask;
    out->stop_pending=diag.twi.stop_pending;out->operation_error=diag.operation_error;
    out->cleanup_error=diag.cleanup_error;return 0;
}
static AhvSensorTrialReport state(void)
{AhvSensorTrialReport r;assert(!ahv_sensor_trial_report(&r) && r.abi_version==1);return r;}
static void ready_tick(void) {model.ticks+=AHV_DIAG_POLL_PERIOD_TICKS;}
static void initialize(void)
{
    init(&model,&diag);model.regs[1][0xfc/4]=0x77777722;
    model.mpu[0x6c]=0x3f;model.mpu[0x1c]=0;
}
static void clean_stop(void)
{
    assert(!ahv_sensor_trial_stop());AhvSensorTrialReport r=state();
    assert(r.phase==AHV_DIAG_POLL_CLOSED && !r.busy && r.stop_requested);
    assert(!r.cleanup_error && !r.poll.owned && !r.poll.diagnostic.mpu_pending);
    assert(!r.poll.diagnostic.twi_pending && !r.poll.diagnostic.stop_pending);
    assert(model.regs[1][0xfc/4]==0x77777722);
    assert(model.mpu[0x6b]==0x48 && model.mpu[0x6c]==0x3f && model.mpu[0x1c]==0);
}
static void guards(void)
{
    AhvSensorTrialReport r=state();assert(!r.selected);
    assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && !opens && !samples);
    assert(ahv_sensor_trial_start(map,device,log_message,1,0)==AHV_SENSOR_INVALID);
    assert(ahv_sensor_trial_start(map,device,log_message,1,1801)==AHV_SENSOR_INVALID);
    assert(ahv_sensor_trial_start(map,device,log_message,2,10)==AHV_SENSOR_INVALID);
    host_cpu=1;
    assert(ahv_sensor_trial_start(map,device,log_message,1,10)==AHV_SENSOR_CONFLICT);
    memset(&r,0xa5,sizeof(r));AhvSensorTrialReport before=r;
    assert(ahv_sensor_trial_report(&r)==AHV_SENSOR_CONFLICT && !memcmp(&r,&before,sizeof(r)));
    assert(ahv_sensor_trial_stop()==AHV_SENSOR_CONFLICT);
    host_cpu=0;host_psr=0x80;
    assert(ahv_sensor_trial_start(map,device,log_message,1,10)==AHV_SENSOR_CONFLICT);
    assert(ahv_sensor_trial_tick()==AHV_SENSOR_CONFLICT);host_psr=0;
    assert(!state().selected && !opens && !start_logs);
    clean_stop();assert(ahv_sensor_trial_start(map,device,log_message,1,10)==AHV_TWI1_BUSY);
}
static void finite(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,3));
    assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && !samples);
    raw_axis(&model,2,16384);ready_tick();assert(!ahv_sensor_trial_tick());
    model.mpu[0x3a]=0;ready_tick();assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY);
    model.mpu[0x3a]=1;ready_tick();assert(!ahv_sensor_trial_tick());
    AhvSensorTrialReport r=state();
    assert(r.limit_reached && r.attempt_limit==3 && r.poll.attempts==3 && r.poll.samples==2);
    assert(r.poll.not_ready==1 && samples==3 && cleanups==1 && limit_logs==1);
    clean_stop();unsigned old=samples;ready_tick();
    assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && samples==old);
    assert(ahv_sensor_trial_start(map,device,log_message,1,3)==AHV_TWI1_BUSY);
}
static void sleeping(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,0,2) && !model.mpu_writes);
    for(unsigned n=0;n<2;n++) {ready_tick();assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY);}
    AhvSensorTrialReport r=state();assert(r.limit_reached && !r.poll.samples && r.poll.not_ready==2);
    clean_stop();assert(!model.mpu_writes && samples==2 && limit_logs==1);
}
static void cadence(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,6));raw_axis(&model,0,16384);
    uint64_t before=model.ticks;unsigned previous=0;
    for(unsigned n=1;n<=18;n++) {
        model.ticks+=960000;int rc=ahv_sensor_trial_tick();
        if(n%3==0) {assert(!rc && samples==++previous);}
        else assert(rc==AHV_SENSOR_NOT_READY && samples==previous);
    }
    AhvSensorTrialReport r=state();assert(r.limit_reached && r.poll.samples==6 && samples==6);
    assert(model.ticks-before>=UINT64_C(17280000));clean_stop();
}
static void busy(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,3));
    stop_in_sample=1;report_in_sample=1;ready_tick();
    assert(ahv_sensor_trial_tick()==AHV_TWI1_BUSY && samples==1);
    AhvSensorTrialReport r=state();assert(r.stop_requested && r.poll.owned && !r.limit_reached);
    ready_tick();assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && samples==1);clean_stop();
}
static void start_stop(void)
{
    stop_in_open=1;assert(ahv_sensor_trial_start(map,device,log_message,1,3)==AHV_TWI1_BUSY);
    assert(state().stop_requested && state().poll.owned);clean_stop();
}
static void log_stop(void)
{
    stop_in_start_log=1;
    assert(ahv_sensor_trial_start(map,device,log_message,1,3)==AHV_TWI1_BUSY);
    AhvSensorTrialReport r=state();
    assert(r.stop_requested && !r.poll.owned && r.operation_error==AHV_TWI1_BUSY);
    clean_stop();assert(state().operation_error==AHV_TWI1_BUSY);
}
static void fault(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,3));ready_tick();model.hold_stop=1;
    assert(ahv_sensor_trial_tick()==AHV_TWI1_TIMEOUT && state().stop_requested);
    assert(ahv_sensor_trial_stop()==AHV_TWI1_TIMEOUT && state().poll.owned);
    model.hold_stop=0;model.persistent_write_error=-83;
    assert(ahv_sensor_trial_stop()==-83 && state().cleanup_error==-83);
    model.persistent_write_error=0;clean_stop();assert(state().operation_error==AHV_TWI1_TIMEOUT);
}
static void limit_fault(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,1));ready_tick();
    /* Sampling only reads; the forced write fault hits limit cleanup. */
    model.persistent_write_error=-83;
    assert(ahv_sensor_trial_tick()==-83 && state().limit_reached && state().poll.owned);
    assert(state().cleanup_error==-83 && limit_logs==1 && samples==1);
    ready_tick();assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && samples==1);
    model.persistent_write_error=0;clean_stop();
}
static void irq(void)
{
    assert(!ahv_sensor_trial_start(map,device,log_message,1,3));host_psr=0x80;
    assert(ahv_sensor_trial_stop()==AHV_SENSOR_CONFLICT && !cleanups);
    AhvSensorTrialReport r=state();assert(r.stop_requested && r.cleanup_error==-4 && r.poll.owned);
    host_psr=0;ready_tick();assert(ahv_sensor_trial_tick()==AHV_SENSOR_NOT_READY && !samples);clean_stop();
}
static void foreign(void)
{
    assert(!ahv_sensor_diag_open(map,device,log_message,1));
    assert(ahv_sensor_trial_start(map,device,log_message,1,3)==AHV_SENSOR_CONFLICT);
    assert(ahv_sensor_trial_stop()==AHV_SENSOR_CONFLICT && !cleanups && state().poll.diagnostic.twi_pending);
    assert(!ahv_sensor_diag_cleanup());clean_stop();
}
int main(int argc,char **argv)
{
    assert(argc==2);initialize();
    if(!strcmp(argv[1],"guards")) guards();
    else if(!strcmp(argv[1],"finite")) finite();
    else if(!strcmp(argv[1],"sleeping")) sleeping();
    else if(!strcmp(argv[1],"cadence")) cadence();
    else if(!strcmp(argv[1],"busy")) busy();
    else if(!strcmp(argv[1],"start-stop")) start_stop();
    else if(!strcmp(argv[1],"log-stop")) log_stop();
    else if(!strcmp(argv[1],"fault")) fault();
    else if(!strcmp(argv[1],"limit-fault")) limit_fault();
    else if(!strcmp(argv[1],"irq")) irq();
    else if(!strcmp(argv[1],"foreign")) foreign();
    else assert(0);
    assert(!guard_depth && guard_enters==guard_leaves && !model.depth && model.enters==model.leaves);
    puts("SYNTHETIC_SENSOR_POLL_TRIAL_PASS");return 0;
}
