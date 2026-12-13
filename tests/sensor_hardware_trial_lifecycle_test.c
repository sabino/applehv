/* SPDX-License-Identifier: MIT */
/* Actual finite/poll/MPU/TWI code on the existing synthetic register model. */
#define main original_diag_fixture_unused_main
#include "sensor_diagnostic_test.c"
#undef main
#include "native_sensor_trial.h"
#include <stdarg.h>

static Model model;
static AhvMpuDiagnostic diag;
static uint32_t host_cpu,host_psr;
static unsigned guard_depth,guard_enters,guard_leaves,opens,samples,cleanups;
static unsigned stop_in_sample,stop_in_start_log,start_logs,limit_logs;
uint32_t ahv_sensor_poll_test_mpidr(void) {return host_cpu;}
uint32_t ahv_sensor_poll_test_psr(void) {return host_psr;}
uint32_t ahv_sensor_poll_test_hz(void) {return 24000000;}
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
        ++start_logs;assert(va_arg(args,unsigned)==1 && va_arg(args,unsigned)==100);
        (void)va_arg(args,int);
        if(stop_in_start_log)assert(ahv_hardware_trial_cleanup()==AHV_TWI1_BUSY);
    } else {
        assert(strstr(format,"TRIAL_LIMIT"));++limit_logs;
        assert(va_arg(args,unsigned)==100);(void)va_arg(args,unsigned);
        (void)va_arg(args,unsigned);(void)va_arg(args,int);
    }
    va_end(args);
}
int ahv_sensor_diag_open(AhvSensorMapIO mapper,AhvSensorMapDevice mapped,
                         AhvSensorPrint logger,uint32_t mode)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);
    assert(mapper==map && mapped==device && logger==log_message && mode==1);++opens;
    AhvTwi1IO ops=io(&model);return ahv_mpu_diag_open(&diag,&ops,mode);
}
int ahv_sensor_diag_sample(AhvAcceleration *out)
{
    assert(!guard_depth && !(host_psr&0x80) && !host_cpu);++samples;
    if(stop_in_sample) {
        assert(ahv_hardware_trial_cleanup()==AHV_TWI1_BUSY);
        assert(ahv_hardware_trial_clean_status()==AHV_TWI1_BUSY);
    }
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
    out->cleanup_error=diag.cleanup_error;out->twi_last_error=(int32_t)diag.twi.last_error;
    out->twi_cleanup_error=diag.twi.cleanup_error;return 0;
}
static AhvSensorTrialReport state(void)
{AhvSensorTrialReport r;assert(!ahv_sensor_trial_report(&r));return r;}
static void start(void)
{
    assert(!ahv_hardware_trial_run(log_message,map,device));
    AhvSensorTrialReport r=state();assert(r.selected && r.mode==1 && r.attempt_limit==100);
    assert(r.phase==AHV_DIAG_POLL_RUNNING && opens==1 && start_logs==1);
}
static void slot(void) {model.ticks+=AHV_DIAG_POLL_PERIOD_TICKS;}
static void cleanup(void)
{
    assert(!ahv_hardware_trial_cleanup());unsigned old_samples=samples;
    assert(!ahv_hardware_trial_clean_status());
    host_psr=0x80;assert(!ahv_hardware_trial_clean_status() && host_psr==0x80);host_psr=0;
    AhvSensorTrialReport r=state();assert(r.stop_requested && !r.busy);
    assert(!r.poll.owned && !r.poll.busy && !r.poll.diagnostic.mpu_pending);
    assert(!r.poll.diagnostic.twi_pending && !r.poll.diagnostic.stop_pending);
    assert(model.mpu[0x6b]==0x48 && model.mpu[0x6c]==0x3f && model.mpu[0x1c]==0);
    assert(model.regs[1][0xfc/4]==0x77777722);
    slot();assert(ahv_sensor_hardware_trial_poll()==AHV_SENSOR_NOT_READY);
    assert(samples==old_samples);assert(ahv_hardware_trial_run(log_message,map,device)==AHV_TWI1_BUSY);
}
static void finite(void)
{
    start();raw_axis(&model,2,16384);
    assert(ahv_sensor_hardware_trial_poll()==AHV_SENSOR_NOT_READY && !samples);
    for(unsigned n=0;n<100;n++) {
        slot();model.mpu[0x3a]=(n%4)!=0;
        int rc=ahv_sensor_hardware_trial_poll();
        assert(rc==(n%4?0:AHV_SENSOR_NOT_READY));
        assert(samples==n+1);
    }
    AhvSensorTrialReport r=state();assert(r.limit_reached && r.poll.attempts==100);
    assert(r.poll.samples==75 && r.poll.not_ready==25 && limit_logs==1 && cleanups==1);
    assert(r.phase==AHV_DIAG_POLL_CLOSED);
    /* The limit's automatic restore is not an explicit wrapper-stop ack. */
    assert(ahv_hardware_trial_clean_status()==AHV_SENSOR_NOT_READY);cleanup();
}
static void fault(void)
{
    start();slot();model.hold_stop=1;
    assert(ahv_sensor_hardware_trial_poll()==AHV_TWI1_TIMEOUT);
    assert(ahv_hardware_trial_cleanup()==AHV_TWI1_TIMEOUT);
    assert(ahv_hardware_trial_clean_status()==AHV_TWI1_TIMEOUT && state().poll.owned);
    model.hold_stop=0;model.persistent_write_error=-83;
    assert(ahv_hardware_trial_cleanup()==-83 && ahv_hardware_trial_clean_status()==-83);
    model.persistent_write_error=0;cleanup();
    AhvSensorTrialReport r=state();assert(r.operation_error==AHV_TWI1_TIMEOUT);
    assert(r.poll.operation_error==AHV_TWI1_TIMEOUT && !r.cleanup_error);
}
static void racing(void)
{
    start();stop_in_sample=1;slot();
    assert(ahv_sensor_hardware_trial_poll()==AHV_TWI1_BUSY && samples==1);
    assert(ahv_hardware_trial_clean_status()==AHV_TWI1_BUSY && state().poll.owned);
    cleanup();assert(state().operation_error==AHV_TWI1_BUSY);
}
static void log_stop(void)
{
    stop_in_start_log=1;
    assert(ahv_hardware_trial_run(log_message,map,device)==AHV_TWI1_BUSY);
    assert(ahv_hardware_trial_clean_status()==AHV_TWI1_BUSY);cleanup();
    assert(state().operation_error==AHV_TWI1_BUSY);
}
static void irq(void)
{
    start();host_psr=0x80;
    assert(ahv_hardware_trial_cleanup()==AHV_SENSOR_CONFLICT && host_psr==0x80 && !cleanups);
    assert(ahv_hardware_trial_clean_status()==AHV_SENSOR_CONFLICT);
    host_psr=0;cleanup();
}
static void foreign(void)
{
    assert(!ahv_sensor_diag_open(map,device,log_message,1));
    assert(ahv_hardware_trial_run(log_message,map,device)==AHV_SENSOR_CONFLICT);
    assert(ahv_hardware_trial_cleanup()==AHV_SENSOR_CONFLICT && !cleanups);
    assert(ahv_hardware_trial_clean_status()==AHV_SENSOR_CONFLICT);
    assert(state().poll.diagnostic.twi_pending);
    assert(!ahv_sensor_diag_cleanup());cleanup();
    assert(state().operation_error==AHV_SENSOR_CONFLICT);
}
int main(int argc,char **argv)
{
    assert(argc==2);init(&model,&diag);model.regs[1][0xfc/4]=0x77777722;
    model.mpu[0x6c]=0x3f;model.mpu[0x1c]=0;
    if(!strcmp(argv[1],"finite"))finite();
    else if(!strcmp(argv[1],"fault"))fault();
    else if(!strcmp(argv[1],"racing"))racing();
    else if(!strcmp(argv[1],"log-stop"))log_stop();
    else if(!strcmp(argv[1],"irq"))irq();
    else if(!strcmp(argv[1],"foreign"))foreign();
    else assert(0);
    assert(!guard_depth && guard_enters==guard_leaves && !model.depth && model.enters==model.leaves);
    puts("SYNTHETIC_SENSOR_HARDWARE_TRIAL_LIFECYCLE_PASS");return 0;
}
