/* SPDX-License-Identifier: MIT */
/* Temporary, unpublished 7E18 trial. Completion returns to normal boot.
 * No automatic reboot or timed watchdog; the normal profile is unchanged. */
#include "native_probe.h"
#include "transfers.h"
#include "../pinephone-xnu-sensors/sensor_diagnostic_native.h"
#include "trial_abi.h"
#ifdef AHV_TRIAL_HOST_TEST
extern void *ahv_trial_test_symbol(uintptr_t);
#define CALL(a,t) ((t)ahv_trial_test_symbol(a))
#else
#define CALL(a,t) ((t)(uintptr_t)(a))
#endif
static AhvUsbPrint print;
static unsigned attempted,sensor_attempted;

int ahv_hardware_trial_cleanup(void)
{
    int sensor=0;
    if(sensor_attempted) sensor=CALL(AHV_TRIAL_SENSOR_CLEANUP,int (*)(void))();
    int usb=ahv_usb_probe_cleanup();
    if(print) print("AHV_HARDWARE_TRIAL_CLEANUP sensor=%d usb=%d\n",sensor,usb);
    return sensor?sensor:usb;
}

int ahv_hardware_trial_run(AhvUsbPrint logger,AhvSensorMapIO mapper,
                           AhvSensorMapDevice device)
{
    if(!logger || !mapper || !device || attempted)return AHV_USB_ARGUMENT;
    attempted=1;print=logger;
    int usb=ahv_usb_lifecycle_probe(logger,2);
    int musb=ahv_usb_musb_observe(logger,mapper,device);
    sensor_attempted=1;
    int sensor=CALL(AHV_TRIAL_SENSOR_OPEN,
        int (*)(AhvSensorMapIO,AhvSensorMapDevice,AhvSensorPrint,uint32_t))(
            mapper,device,logger,AHV_MPU_DIAG_TEMPORARY_WAKE);
    AhvMpu6050Snapshot snapshot;
    if(!sensor) sensor=CALL(AHV_TRIAL_SENSOR_PROBE,int (*)(AhvMpu6050Snapshot *))(&snapshot);
    for(unsigned i=0;!sensor && i<3;++i) {
        AhvAcceleration value;
        sensor=CALL(AHV_TRIAL_SENSOR_SAMPLE,int (*)(AhvAcceleration *))(&value);
    }
    int cleanup=ahv_hardware_trial_cleanup();
    const AhvUsbProbeReport *r=ahv_usb_probe_report();
    print("AHV_HARDWARE_TRIAL_RESULT usb=%d cycles=%u ctor=%u delete=%u meta=%u/%u owned=%u musb=%d sensor=%d cleanup=%d published=0\n",
        usb,r->cycles,r->constructed,r->deleted,r->meta_before,r->meta_after,r->owned,musb,sensor,cleanup);
    if(cleanup || r->owned)return cleanup?cleanup:AHV_USB_BUSY;
    print("AHV_HARDWARE_TRIAL_DONE diagnostics recorded; continuing normal boot; no automatic reboot\n");
    return 0;
}
