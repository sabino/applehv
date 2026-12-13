/* SPDX-License-Identifier: MIT */
/* Original measured-counter and entry-lifetime fixture; no real hardware. */
#include "native_transport.h"
#include "native_publication.h"
#include "native_timer.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int ahv_hardware_trial_run(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice,AhvUsbPhyCableRead);
int ahv_usb_transport_trial_poll(void);
int ahv_hardware_trial_cleanup(void);
enum { HZ=24000000 };
#ifndef AHV_USB_TRIAL_ACTIVE_SECONDS
#define AHV_USB_TRIAL_ACTIVE_SECONDS 80
#endif
static uint64_t ticks,origin,start_ticks;
static uint32_t hz=HZ;
static unsigned counter_calls,frequency_calls,start_calls,timer_starts;
static unsigned cleanup_calls,timer_cleanups,hardware_callbacks,polls,gates;
static unsigned waits,dones,cancels,wait_faults,starts,cutoffs,final_timer;
static unsigned cancel_in_counter,cancel_in_admission,cancel_in_log,cancel_in_start;
static unsigned edge_rollback,edge_frequency,start_error,timer_error;
static unsigned diagnostic_polls;
static AhvUsbNativeTransportReport transport;
static AhvUsbNativeTimerReport timer;
static AhvUsbPublicationReport publication;
static AhvUsbPhyNativeReport phy;
void ahv_test_diagnostic_poll(void)
{assert(!gates);++diagnostic_polls;}

uint64_t ahv_usb_transport_trial_test_counter(void)
{
    ++counter_calls;
    if(cancel_in_counter && counter_calls==2) {
        assert(!ahv_hardware_trial_cleanup());
        assert(!start_calls && !cleanup_calls && !timer_cleanups);
    }
    return edge_rollback && counter_calls==3?ticks-1:ticks;
}
uint32_t ahv_usb_transport_trial_test_frequency(void)
{
    ++frequency_calls;
    if(cancel_in_admission && frequency_calls==1)
        assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
    return edge_frequency && frequency_calls==3?HZ-1:hz;
}
static uintptr_t map(uintptr_t address,uint32_t bytes)
{assert(address==0x01c19000 && bytes==4096);++hardware_callbacks;return 0xc1000000;}
static uintptr_t other_map(uintptr_t address,uint32_t bytes)
{(void)address;(void)bytes;assert(0);return 0;}
static uintptr_t device(uintptr_t address,uintptr_t first,uintptr_t end,uint32_t flags)
{assert(address==0xc1000000 && first==0x01c19000 && end==0x01c1a000 && flags==3);++hardware_callbacks;return address+4096;}
static int cable(uint8_t *present)
{++hardware_callbacks;*present=1;return 0;}
static void logger(const char *format,...)
{
    char text[1024];va_list arguments;va_start(arguments,format);
    int n=vsnprintf(text,sizeof(text),format,arguments);va_end(arguments);
    assert(n>=0 && (unsigned)n<sizeof(text) && !gates);
    if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_WAIT delay-")) {
        ++waits;assert(!start_calls && !timer_starts && !hardware_callbacks);
        assert(strstr(text,"delay-seconds=30 deadline-seconds=80 hz=24000000 started=0 resources=0"));
        if(cancel_in_log==1)assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
    } else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_WAIT_DONE")) {
        ++dones;assert(!start_calls && !hardware_callbacks);
        if(cancel_in_log==2) {
            assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
            assert(ahv_usb_transport_trial_poll()==AHV_USB_BUSY);
            assert(ahv_hardware_trial_run(logger,map,device,cable)==AHV_USB_ARGUMENT);
        }
    } else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_WAIT_CANCEL")) {
        ++cancels;assert(!hardware_callbacks && !start_calls && !cleanup_calls && !timer_cleanups);
    } else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_WAIT_FAULT")) {
        ++wait_faults;assert(!hardware_callbacks && !start_calls);
    } else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_START "))++starts;
    else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_CUTOFF"))++cutoffs;
    else if(strstr(text,"AHV_USB_TRANSPORT_TRIAL_TIMER callbacks=")) {
        ++final_timer;
#if defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
        assert(cleanup_calls && timer_cleanups && timer.stopping && !timer.attached && !timer.armed);
#endif
    }
}
int ahv_usb_native_transport_start(AhvUsbPrint print,AhvUsbMapIO mapping,
                                 AhvUsbMapDevice device_mapping,
                                 AhvUsbPhyCableRead cable_read,const char *serial)
{
    assert(print==logger && mapping==map && device_mapping==device && cable_read==cable);
    assert(!strcmp(serial,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"));
    assert(++start_calls==1);start_ticks=ticks;
    if(cancel_in_start) {
        assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
        assert(ahv_usb_transport_trial_poll()==AHV_USB_BUSY);
    }
    assert(mapping(0x01c19000,4096)==0xc1000000);
    assert(device_mapping(0xc1000000,0x01c19000,0x01c1a000,3)==0xc1001000);
    uint8_t present=0;assert(!cable_read(&present) && present==1);
    transport.started=!start_error;transport.error=start_error?AHV_USB_IO:0;
    return start_error?AHV_USB_IO:0;
}
int ahv_usb_native_transport_poll(void){++polls;assert(start_calls==1);return 0;}
int ahv_usb_native_transport_cleanup(void)
{
    ++cleanup_calls;
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
    if(timer_starts && !timer_error)assert(timer.stopping && !timer.attached && !timer.armed);
#endif
    transport.stopping=1;return transport.started?AHV_USB_BUSY:0;
}
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void){return &transport;}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void){return &publication;}
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void){return &phy;}
int ahv_usb_native_controller_serialized(int (*action)(void *),void *context)
{assert(start_calls && !gates);gates=1;int rc=action(context);gates=0;return rc;}
int ahv_usb_native_timer_start(AhvUsbPrint print,const char *build,const char *hash)
{
    assert(print==logger && !strcmp(build,"7E18") && !strcmp(hash,AHV_USB_TIMER_KERNEL_SHA256));
    ++timer_starts;assert(start_calls==1 && timer_starts==1);
    if(timer_error)return AHV_USB_IO;
    timer=(AhvUsbNativeTimerReport){.guards_valid=1,.owned=1,.attached=1,.armed=1,
        .owner_retained=1,.loop_retained=1,.requested_interval_ms=1};return 0;
}
int ahv_usb_native_timer_cleanup(void)
{++timer_cleanups;timer.stopping=1;timer.attached=timer.armed=0;return timer.owned?AHV_USB_BUSY:0;}
const AhvUsbNativeTimerReport *ahv_usb_native_timer_report(void){return &timer;}
static void no_resources(void)
{assert(!start_calls && !timer_starts && !hardware_callbacks && !cleanup_calls && !timer_cleanups);}
static void cannot_restart(void)
{
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    unsigned before=diagnostic_polls;
#endif
    assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    assert(diagnostic_polls==before+1);
#endif
    assert(ahv_hardware_trial_run(logger,map,device,cable)==AHV_USB_ARGUMENT);
}
int main(int argc,char **argv)
{
    assert(argc==2);const char *scenario=argv[1];
    origin=ticks=UINT64_C(10000000000); /* Exercise both words of CNTVCT. */
    if(!strcmp(scenario,"low-word-wrap"))origin=ticks=UINT64_C(0xfffffff0);
    if(!strcmp(scenario,"full-wrap"))origin=ticks=UINT64_MAX-UINT64_C(24000000)*15;
    if(!strcmp(scenario,"cancel-admission"))cancel_in_admission=1;
    if(!strcmp(scenario,"cancel-wait-log"))cancel_in_log=1;
    if(!strcmp(scenario,"cancel-start-log"))cancel_in_log=2;
    if(!strcmp(scenario,"cancel-start-call"))cancel_in_start=1;
    if(!strcmp(scenario,"cancel-poll-counter"))cancel_in_counter=1;
    if(!strcmp(scenario,"start-edge-rollback"))edge_rollback=1;
    if(!strcmp(scenario,"start-edge-frequency"))edge_frequency=1;
    if(!strcmp(scenario,"start-error"))start_error=1;
    if(!strcmp(scenario,"timer-error"))timer_error=1;
    assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    assert(diagnostic_polls==1);
#else
    assert(!diagnostic_polls);
#endif
    assert(!ahv_hardware_trial_cleanup());no_resources();
    if(!strcmp(scenario,"invalid")) {
        assert(ahv_hardware_trial_run(0,map,device,cable)==AHV_USB_ARGUMENT);
        assert(ahv_hardware_trial_run(logger,0,device,cable)==AHV_USB_ARGUMENT);
        assert(ahv_hardware_trial_run(logger,map,0,cable)==AHV_USB_ARGUMENT);
        assert(ahv_hardware_trial_run(logger,map,device,0)==AHV_USB_ARGUMENT);
        no_resources();
    }
    if(!strcmp(scenario,"initial-frequency")) {
        hz=HZ-1;assert(ahv_hardware_trial_run(logger,map,device,cable)==AHV_USB_NOT_READY);
        no_resources();hz=HZ;cannot_restart();assert(!ahv_hardware_trial_cleanup());
        no_resources();puts("SYNTHETIC_USB_START_DELAY_PASS");return 0;
    }
    assert(!ahv_hardware_trial_run(logger,map,device,cable));assert(waits==1);no_resources();
    assert(ahv_hardware_trial_run(logger,other_map,device,cable)==AHV_USB_ARGUMENT);
    if(!strcmp(scenario,"cancel") || !strcmp(scenario,"cancel-admission") || !strcmp(scenario,"cancel-wait-log")) {
        assert(!ahv_hardware_trial_cleanup());assert(cancels==1);no_resources();
        ticks+=UINT64_C(24000000)*100;cannot_restart();
        assert(!ahv_hardware_trial_cleanup());assert(cancels==1);no_resources();
    } else if(!strcmp(scenario,"backwards-origin") || !strcmp(scenario,"backwards-last") ||
              !strcmp(scenario,"changed-frequency") || !strcmp(scenario,"deadline") ||
              !strcmp(scenario,"past-deadline") || !strcmp(scenario,"full-wrap")) {
        if(!strcmp(scenario,"backwards-last")) {
            ticks=origin+UINT64_C(24000000)*20;assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
            no_resources();--ticks;
        } else if(!strcmp(scenario,"backwards-origin"))--ticks;
        else if(!strcmp(scenario,"changed-frequency"))hz=HZ+1;
        else ticks=origin+UINT64_C(24000000)*(!strcmp(scenario,"past-deadline")?81:80);
        int expected=strstr(scenario,"deadline")?AHV_USB_TIMEOUT:
            !strcmp(scenario,"changed-frequency")?AHV_USB_NOT_READY:AHV_USB_IO;
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
        unsigned before=diagnostic_polls;
#endif
        assert(ahv_usb_transport_trial_poll()==expected);assert(wait_faults==1);no_resources();
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
        assert(diagnostic_polls==before+1);
#endif
        hz=HZ;cannot_restart();assert(!ahv_hardware_trial_cleanup());no_resources();
    } else {
        if(!cancel_in_counter && !edge_rollback && !edge_frequency) {
            ticks=origin+UINT64_C(24000000)*30-1;
            assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);no_resources();
        }
        ticks=origin+UINT64_C(24000000)*(!strcmp(scenario,"late-start")?79:30);
        int rc=ahv_usb_transport_trial_poll();
        if(cancel_in_counter) {
            assert(rc==AHV_USB_NOT_READY && cancels==1 && !dones);no_resources();cannot_restart();
        } else if(edge_rollback || edge_frequency) {
            assert(rc==(edge_rollback?AHV_USB_IO:AHV_USB_NOT_READY));assert(dones==1 && wait_faults==1);
            no_resources();cannot_restart();assert(!ahv_hardware_trial_cleanup());no_resources();
        } else {
            assert(rc==((start_error || timer_error)?AHV_USB_IO:0));
            assert(start_calls==1 && starts==1 && dones==1 && hardware_callbacks==3);
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
            assert(timer_starts==!start_error);
#else
            assert(!timer_starts);
#endif
            assert(ahv_hardware_trial_run(logger,map,device,cable)==AHV_USB_ARGUMENT);
            if(start_error || timer_error) {
                cannot_restart();assert(ahv_hardware_trial_cleanup()==(start_error?0:AHV_USB_BUSY));
            } else {
                /* Waiting never consumes the independently configured active
                 * interval; an extended interval still rejects WAIT at80s. */
                ticks=start_ticks+UINT64_C(24000000)*AHV_USB_TRIAL_ACTIVE_SECONDS-1;
                assert(!ahv_usb_transport_trial_poll());assert(!cleanup_calls && !timer_cleanups);
                ticks=start_ticks+UINT64_C(24000000)*AHV_USB_TRIAL_ACTIVE_SECONDS;
                assert(ahv_usb_transport_trial_poll()==AHV_USB_TIMEOUT && cutoffs==1);
                assert(cleanup_calls==1);
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
                assert(timer_cleanups==1);
#endif
                cannot_restart();assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
            }
        }
    }
    puts("SYNTHETIC_USB_START_DELAY_PASS");return 0;
}
