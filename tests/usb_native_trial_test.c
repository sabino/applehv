/* Original synthetic trial orchestration fixture; no kernel or device. */
#include "native_probe.h"
#include "transfers.h"
#include "../platform/native/pinephone-xnu-sensors/sensor_diagnostic_native.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
int ahv_hardware_trial_run(AhvUsbPrint,AhvSensorMapIO,AhvSensorMapDevice);
int ahv_hardware_trial_cleanup(void);
static unsigned scenario,opens,probes,samples,cleans,observes,usb_clean;
static AhvUsbProbeReport report;
static void logger(const char *format,...) {(void)format;}
static uintptr_t map(uintptr_t p,uint32_t n) {(void)n;return p;}
static uintptr_t device(uintptr_t p,uintptr_t a,uintptr_t b,uint32_t f)
{(void)a;(void)f;return p+(b-a);}
int ahv_usb_lifecycle_probe(AhvUsbPrint p,unsigned n)
{
    assert(p==logger && n==2);
    report=(AhvUsbProbeReport){.cycles=2,.constructed=2,.deleted=2,.owned=scenario==4};
    return scenario==3?AHV_USB_IO:0;
}
int ahv_usb_probe_cleanup(void) {++usb_clean;return 0;}
const AhvUsbProbeReport *ahv_usb_probe_report(void) {return &report;}
int ahv_usb_musb_observe(AhvUsbPrint p,AhvUsbMapIO m,AhvUsbMapDevice d)
{assert(p==logger && m==map && d==device);++observes;return AHV_USB_NOT_READY;}
static int open_sensor(AhvSensorMapIO m,AhvSensorMapDevice d,AhvSensorPrint p,uint32_t mode)
{assert(m==map && d==device && p==logger && mode==1);++opens;return scenario==2?-22:0;}
static int probe(AhvMpu6050Snapshot *p) {assert(p);++probes;return 0;}
static int sample(AhvAcceleration *p) {assert(p);++samples;return 0;}
static int cleanup(void) {++cleans;return scenario==1?-23:0;}
void *ahv_trial_test_symbol(uintptr_t value)
{
    switch(value) {
    case 1:return (void *)open_sensor;
    case 2:return (void *)probe;
    case 3:return (void *)sample;
    case 4:return (void *)cleanup;
    default:assert(0);return 0;
    }
}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=(unsigned)strtoul(argv[1],0,10);assert(scenario<=4);
    assert(ahv_hardware_trial_run(0,map,device)==AHV_USB_ARGUMENT);
    int rc=ahv_hardware_trial_run(logger,map,device);
    assert(opens==1 && cleans==1 && usb_clean==1 && observes==1);
    assert(probes==(scenario==2?0u:1u));assert(samples==(scenario==2?0u:3u));
    assert(rc==(scenario==1?-23:scenario==4?AHV_USB_BUSY:0));
    assert(ahv_hardware_trial_run(logger,map,device)==AHV_USB_ARGUMENT);
    assert(ahv_hardware_trial_cleanup()==(scenario==1?-23:0));
    assert(cleans==2 && usb_clean==2);
    puts("synthetic trial: cleanup gates normal boot; no automatic reboot");return 0;
}
