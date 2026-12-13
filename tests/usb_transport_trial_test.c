/* SPDX-License-Identifier: MIT */
/* Original wrapper fixture. Timer/MMIO stubs are not physical observations. */
#include "native_transport.h"
#include "native_publication.h"
#include "native_timer.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int ahv_hardware_trial_run(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice,AhvUsbPhyCableRead);
int ahv_usb_transport_trial_poll(void);
int ahv_hardware_trial_cleanup(void);
static const char *scenario;
static uint64_t ticks;
static unsigned starts,polls,cleanups,timer_starts,timer_cleanups,serializations;
static AhvUsbNativeTransportReport transport;
static AhvUsbNativeTimerReport timer;
static AhvUsbPublicationReport publication;
static AhvUsbPhyNativeReport phy;
static int is(const char *s){return !strcmp(scenario,s);}
static void logger(const char *format,...){(void)format;}
static uintptr_t map(uintptr_t a,uint32_t n){(void)n;return a;}
static uintptr_t device(uintptr_t a,uintptr_t b,uintptr_t c,uint32_t d)
{(void)b;(void)c;(void)d;return a;}
static int cable(uint8_t *out){*out=1;return 0;}
uint64_t ahv_usb_transport_trial_test_counter(void){return ticks;}
uint32_t ahv_usb_transport_trial_test_frequency(void){return is("frequency")?1:24000000u;}
int ahv_usb_native_transport_start(AhvUsbPrint p,AhvUsbMapIO m,AhvUsbMapDevice d,
    AhvUsbPhyCableRead c,const char *s)
{
    assert(p==logger && m==map && d==device && c==cable && strlen(s)==40);
    ++starts;transport.started=1;
    return is("transport-failure")?AHV_USB_IO:0;
}
int ahv_usb_native_transport_poll(void){++polls;return 0;}
int ahv_usb_native_transport_cleanup(void)
{
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
    assert(timer_cleanups && (!timer.owned ||
        (timer.stopping && !timer.attached && !timer.armed)));
#endif
    ++cleanups;transport.stopping=1;return AHV_USB_BUSY;
}
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void){return &transport;}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void){return &publication;}
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void){return &phy;}
int ahv_usb_native_controller_serialized(int (*action)(void *),void *context)
{
    ++serializations;
    if(is("gate-failure"))return AHV_USB_NOT_READY;
    return action(context);
}
int ahv_usb_native_timer_start(AhvUsbPrint p,const char *b,const char *s)
{
    assert(p==logger && !strcmp(b,"7E18") && !strcmp(s,AHV_USB_TIMER_KERNEL_SHA256));
    ++timer_starts;
    if(is("timer-failure"))return AHV_USB_IO;
    timer=(AhvUsbNativeTimerReport){.guards_valid=1,.owned=1,.attached=1,
        .armed=1,.owner_retained=1,.loop_retained=1,.requested_interval_ms=1};
    if(is("bad-postcondition"))timer.guards_valid=0;
    return 0;
}
int ahv_usb_native_timer_cleanup(void)
{
    ++timer_cleanups;timer.stopping=1;
    if(is("gate-failure"))return AHV_USB_NOT_READY;
    if(is("cleanup-failure"))return AHV_USB_IO;
    if(is("source-live"))return AHV_USB_BUSY;
    timer.attached=timer.armed=0;
    return timer.owned?AHV_USB_BUSY:0;
}
const AhvUsbNativeTimerReport *ahv_usb_native_timer_report(void){return &timer;}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];
    assert(!ahv_hardware_trial_cleanup() && !cleanups && !timer_cleanups);
    assert(ahv_hardware_trial_run(0,map,device,cable)==AHV_USB_ARGUMENT);
    int rc=ahv_hardware_trial_run(logger,map,device,cable);
    if(is("frequency")) {
        assert(rc==AHV_USB_NOT_READY && !starts && !timer_starts);
    } else if(is("transport-failure")) {
        assert(rc==AHV_USB_IO && starts==1 && !timer_starts);
    } else {
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
        if(is("timer-failure") || is("bad-postcondition") || is("gate-failure")) {
            assert(rc==(is("timer-failure")?AHV_USB_IO:AHV_USB_NOT_READY));
            assert(timer_starts==1 && timer_cleanups==1);
            assert(cleanups==(is("gate-failure")?0u:1u));
            assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
        } else {
            assert(!rc && timer_starts==1);
            if(is("callback-failure")) {timer.error=AHV_USB_IO;timer.stopping=1;}
            rc=ahv_usb_transport_trial_poll();
            assert(!polls); /* Supervisor never doubles the timer's PIO poll. */
            if(is("callback-failure")) {
                assert(rc==AHV_USB_IO && timer_cleanups==1 && cleanups==1);
                assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
            } else {
                assert(!rc && serializations>=2);
                ticks=UINT64_C(24000000)*80u;
                assert(ahv_usb_transport_trial_poll()==AHV_USB_TIMEOUT);
                assert(timer_cleanups==1);
                if(is("cleanup-failure") || is("source-live"))assert(!cleanups);
                else assert(cleanups==1 && timer.owned && timer.owner_retained && timer.loop_retained);
            }
        }
#else
        assert(!rc && starts==1 && !timer_starts);
        assert(!ahv_usb_transport_trial_poll() && polls==1);
        ticks=UINT64_C(24000000)*80u;
        assert(ahv_usb_transport_trial_poll()==AHV_USB_TIMEOUT);
        assert(cleanups==1 && !timer_cleanups && !serializations);
#endif
    }
    assert(ahv_hardware_trial_run(logger,map,device,cable)==AHV_USB_ARGUMENT);
    puts("SYNTHETIC_USB_TRANSPORT_TRIAL_PASS");return 0;
}
