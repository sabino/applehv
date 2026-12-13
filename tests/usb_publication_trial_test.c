/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_publication.h"
#ifndef AHV_TEST_POLL_SECONDS
#define AHV_TEST_POLL_SECONDS 30
#endif
extern int ahv_hardware_trial_run(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice);
extern int ahv_hardware_trial_cleanup(void);
extern int ahv_usb_publication_trial_poll(void);
static uint64_t ticks;
static uint32_t hz=24000000;
static unsigned calls,stops,scenario;
static AhvUsbPublicationReport report;
static char output[8192];
static size_t used;
uint64_t ahv_usb_publication_trial_test_counter(void){return ticks;}
uint32_t ahv_usb_publication_trial_test_frequency(void){return hz;}
static void log_message(const char *format,...)
{
    va_list args;va_start(args,format);
    int n=vsnprintf(output+used,sizeof(output)-used,format,args);va_end(args);
    assert(n>=0 && (size_t)n<sizeof(output)-used);used+=(size_t)n;
}
static uintptr_t map(uintptr_t address,uint32_t n)
{(void)address;(void)n;assert(!"trial must not map MMIO");return 0;}
static uintptr_t device(uintptr_t map_address,uintptr_t physical,uintptr_t virtual_address,uint32_t n)
{(void)map_address;(void)physical;(void)virtual_address;(void)n;assert(!"trial must not map devices");return 0;}
int ahv_usb_native_controller_start(AhvUsbPrint logger,const AhvUsbTransport *t,const char *serial,
                                    uint8_t attributes,uint8_t max_power)
{
    assert(logger==log_message && strlen(serial)==40 && attributes==0xc0 && max_power==50);
    assert(!t->ready(t->context) && !t->cable(t->context) && t->speed(t->context)==-1);
    assert(!t->connect(t->context,0) && t->connect(t->context,1)==AHV_USB_NOT_READY);
    assert(t->stage_address(t->context,0)==AHV_USB_NOT_READY);
    assert(t->apply_address(t->context,0)==AHV_USB_NOT_READY);
    assert(t->enable(t->context,1,2,64,0,64)==AHV_USB_NOT_READY);
    assert(t->disable(t->context,1)==AHV_USB_NOT_READY);
    assert(t->stall(t->context,1,1)==AHV_USB_NOT_READY);
    assert(t->halted(t->context,1)==AHV_USB_NOT_READY);
    assert(t->reset_toggle(t->context,1)==AHV_USB_NOT_READY);
    assert(t->flush(t->context,1)==AHV_USB_NOT_READY);
    assert(!t->flush(t->context,0) && !t->flush(t->context,0x80));
    report.connected=1;
    assert(t->flush(t->context,0x80)==AHV_USB_NOT_READY);
    report.connected=0;report.submissions=1;
    assert(t->flush(t->context,0)==AHV_USB_NOT_READY);
    report.submissions=0;report.completions=1;
    assert(t->flush(t->context,0x80)==AHV_USB_NOT_READY);
    report.completions=0;
    report=(AhvUsbPublicationReport){.owned=1,.started=1,.published=1,.pending_functions=1};
    return scenario==4?AHV_USB_IO:0;
}
int ahv_usb_native_controller_poll(void)
{
    ++calls;
    if(calls==2) {
        report.pending_functions=0;report.planned=1;report.descriptors_ready=1;
        report.descriptor_bytes=62;
    }
    if(scenario==3)report.connected=1;
    return AHV_USB_NOT_READY;
}
int ahv_usb_native_controller_stop(void){++stops;return AHV_USB_NOT_READY;}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void){return &report;}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=(unsigned)atoi(argv[1]);
    if(scenario==1)hz=1000000;
    int rc=ahv_hardware_trial_run(log_message,map,device);
    assert(ahv_hardware_trial_run(log_message,map,device)==AHV_USB_ARGUMENT);
    if(scenario==1) {
        assert(rc==AHV_USB_NOT_READY && !report.owned && !calls);
        assert(ahv_usb_publication_trial_poll()==AHV_USB_NOT_READY);
        assert(!ahv_hardware_trial_cleanup());
        assert(strstr(output,"counter-frequency"));
    } else if(scenario==4) {
        assert(rc==AHV_USB_IO && report.owned);
        assert(ahv_usb_publication_trial_poll()==AHV_USB_NOT_READY && !calls);
    } else {
        assert(!rc);
        if(scenario==2) {
            ticks=UINT64_C(24000000)*AHV_TEST_POLL_SECONDS;
            assert(ahv_usb_publication_trial_poll()==AHV_USB_TIMEOUT && !calls);
            assert(strstr(output,"TRIAL_TIMEOUT"));
        } else if(scenario==3) {
            assert(ahv_usb_publication_trial_poll()==AHV_USB_IO && stops==1);
            assert(strstr(output,"unexpected-connect"));
        } else {
            assert(ahv_usb_publication_trial_poll()==AHV_USB_NOT_READY);
            ticks+=2400000;
            assert(!ahv_usb_publication_trial_poll() && calls==2);
            assert(strstr(output,"TRIAL_ACCEPTED stock-pending=0 pipes=5 descriptor=62 connect=0 hardware=0"));
            assert(ahv_usb_publication_trial_poll()==AHV_USB_NOT_READY && calls==2);
        }
        assert(ahv_hardware_trial_cleanup()==AHV_USB_NOT_READY && report.owned);
        assert(strstr(output,"child-drain=unproven recovery=watchdog"));
    }
    puts("SYNTHETIC_USB_PUBLICATION_TRIAL_PASS");return 0;
}
