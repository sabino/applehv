/* SPDX-License-Identifier: MIT */
/* Explicit disconnected stock-family diagnostic, not a production driver.
 * The parent profile owns early WDOG0/RTC recovery and the periodic normal
 * thread callback. This module never maps MMIO, changes clocks/PHY/PMIC, enables
 * the USB pull-up, or suppresses the trial watchdog. */
#include "native_publication.h"
#include "trial_abi.h"
#ifndef AHV_USB_TRIAL_SYNTHETIC_SERIAL
#error An explicitly synthetic 40-hex research serial must be supplied by the trial builder
#endif
#ifndef AHV_USB_PUBLICATION_POLL_SECONDS
#define AHV_USB_PUBLICATION_POLL_SECONDS 30
#endif
#if AHV_USB_PUBLICATION_POLL_SECONDS < 1 || AHV_USB_PUBLICATION_POLL_SECONDS > 90
#error Disconnected publication polling must remain within the outer recovery lease
#endif
#ifdef AHV_USB_PUBLICATION_TRIAL_HOST_TEST
extern uint64_t ahv_usb_publication_trial_test_counter(void);
extern uint32_t ahv_usb_publication_trial_test_frequency(void);
#define counter ahv_usb_publication_trial_test_counter
#define frequency ahv_usb_publication_trial_test_frequency
#else
static uint64_t counter(void)
{
    uint32_t low,high;__asm__ volatile("mrrc p15,0,%0,%1,c14":"=r"(low),"=r"(high));
    return ((uint64_t)high<<32)|low;
}
static uint32_t frequency(void)
{
    uint32_t hz;__asm__ volatile("mrc p15,0,%0,c14,c0,0":"=r"(hz));return hz;
}
#endif
static AhvUsbPrint print;
static uint64_t started;
static unsigned attempted,finished,polls,last_pending=UINT32_MAX,last_plan=UINT32_MAX;
static int off(void *context)
{(void)context;return 0;}
static int speed(void *context)
{(void)context;return -1;}
static int connect(void *context,int on)
{(void)context;return on?AHV_USB_NOT_READY:0;}
static int address(void *context,uint8_t value)
{(void)context;(void)value;return AHV_USB_NOT_READY;}
static int enable(void *context,uint8_t ep,uint8_t type,uint16_t mps,uint8_t interval,uint16_t fifo)
{
    (void)context;(void)ep;(void)type;(void)mps;(void)interval;(void)fifo;
    return AHV_USB_NOT_READY;
}
static int endpoint(void *context,uint8_t ep)
{(void)context;(void)ep;return AHV_USB_NOT_READY;}
static int stall(void *context,uint8_t ep,int on)
{(void)context;(void)ep;(void)on;return AHV_USB_NOT_READY;}
static int empty_control_flush(void *context,uint8_t ep)
{
    (void)context;
    const AhvUsbPublicationReport *r=ahv_usb_native_controller_report();
    /* This diagnostic has no hardware/FIFO owner, always returns ready=false,
     * and cannot admit a request. Stock disconnect still aborts empty EP0
     * after planning. Only that provably empty state needs no operation.
     * Real transports retain their actual flush/readback failure contract. */
    if((ep!=0 && ep!=0x80) || r->connected || r->submissions || r->completions)
        return AHV_USB_NOT_READY;
    return 0;
}
int ahv_hardware_trial_run(AhvUsbPrint logger,AhvUsbMapIO mapper,AhvUsbMapDevice device)
{
    if(!logger || !mapper || !device || attempted)return AHV_USB_ARGUMENT;
    attempted=1;print=logger;
    if(frequency()!=24000000u) {
        finished=1;
        print("AHV_USB_PUBLICATION_TRIAL_REJECT counter-frequency\n");return AHV_USB_NOT_READY;
    }
    started=counter();
    AhvUsbTransport transport={0,off,off,speed,connect,address,address,enable,endpoint,
        stall,endpoint,endpoint,empty_control_flush};
    int rc=ahv_usb_native_controller_start(logger,&transport,AHV_USB_TRIAL_SYNTHETIC_SERIAL,
        0xc0,50); /* Self-powered descriptor, 100 mA ceiling; no charger write. */
    const AhvUsbPublicationReport *r=ahv_usb_native_controller_report();
    print("AHV_USB_PUBLICATION_TRIAL_START rc=%d owned=%u started=%u published=%u connect=%u hardware=0 watchdog=parent-owned poll-limit-ms=%u\n",
        rc,r->owned,r->started,r->published,r->connected,
        AHV_USB_PUBLICATION_POLL_SECONDS*1000u);
    if(rc)finished=1;
    return rc;
}
/* No wait/yield loop: the parent's measured periodic hook calls this entry. */
int ahv_usb_publication_trial_poll(void)
{
    if(!attempted || !print)return AHV_USB_NOT_READY;
    if(finished)return AHV_USB_NOT_READY;
    uint64_t now=counter();
    if(now<started || now-started>=UINT64_C(24000000)*AHV_USB_PUBLICATION_POLL_SECONDS) {
        finished=1;
        const AhvUsbPublicationReport *r=ahv_usb_native_controller_report();
        print("AHV_USB_PUBLICATION_TRIAL_TIMEOUT polls=%u pending=%u plan=%u descriptor=%u owned=%u connect=%u hardware=0\n",
            polls,r->pending_functions,r->planned,r->descriptor_bytes,r->owned,r->connected);
        return AHV_USB_TIMEOUT;
    }
    int rc=ahv_usb_native_controller_poll();++polls;
    const AhvUsbPublicationReport *r=ahv_usb_native_controller_report();
    if(r->pending_functions!=last_pending || r->planned!=last_plan ||
       (rc && rc!=AHV_USB_NOT_READY)) {
        print("AHV_USB_PUBLICATION_TRIAL_POLL n=%u rc=%d pending=%u plan=%u descriptor=%u ready=%u connect=%u owned=%u error=%d\n",
            polls,rc,r->pending_functions,r->planned,r->descriptor_bytes,r->descriptors_ready,
            r->connected,r->owned,r->error);
        last_pending=r->pending_functions;last_plan=r->planned;
    }
    if(r->connected) {
        finished=1;print("AHV_USB_PUBLICATION_TRIAL_REJECT unexpected-connect\n");
        (void)ahv_usb_native_controller_stop();return AHV_USB_IO;
    }
    if(rc && rc!=AHV_USB_NOT_READY) {finished=1;return rc;}
    if(!r->pending_functions && r->planned && r->descriptors_ready && r->descriptor_bytes>=62) {
        finished=1;
        print("AHV_USB_PUBLICATION_TRIAL_ACCEPTED stock-pending=0 pipes=5 descriptor=%u connect=0 hardware=0 owned=%u\n",
            r->descriptor_bytes,r->owned);
        return 0;
    }
    return rc?rc:AHV_USB_NOT_READY;
}
int ahv_hardware_trial_cleanup(void)
{
    const AhvUsbPublicationReport *r=ahv_usb_native_controller_report();
    if(!r->owned)return 0;
    int rc=ahv_usb_native_controller_stop();
    if(print)print("AHV_USB_PUBLICATION_TRIAL_CLEANUP rc=%d owned=%u child-drain=unproven recovery=watchdog\n",
        rc,r->owned);
    return rc?rc:AHV_USB_BUSY;
}
