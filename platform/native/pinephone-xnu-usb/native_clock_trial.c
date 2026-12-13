/* SPDX-License-Identifier: MIT */
/* Explicit two-cycle unpublished USB trial; no sensor or PHY mutations.
 * This entry is only for an early-WDOG, RTC-recovery, volatile-write profile.
 * Completion stops IRQ pets and lets that watchdog return to Jumpdrive.
 * It is not a stock clean shutdown or a production runtime deadline. */
#include "clock_native.h"
#include "transfers.h"
static unsigned attempted;
int ahv_hardware_trial_cleanup(void)
{
    int clock=ahv_usb_clock_native_cleanup();
    int object=ahv_usb_probe_cleanup();
    return clock?clock:object;
}
int ahv_hardware_trial_run(AhvUsbPrint log,AhvUsbMapIO map,AhvUsbMapDevice device)
{
    if(!log || !map || !device || attempted)return AHV_USB_ARGUMENT;
    uintptr_t ccu=map(0x01c20000u,4096);
    if(!ccu || device(ccu,0x01c20000u,0x01c21000u,3)!=ccu+4096 ||
       (*(volatile uint32_t *)(ccu+0xcb4)&3u)!=1u ||
       (*(volatile uint32_t *)(ccu+0xcb8)&0xf1u)!=0xb1u)
        return AHV_USB_NOT_READY;
    attempted=1;
    int object=ahv_usb_lifecycle_probe(log,2);
    int clock=object?object:ahv_usb_clock_native_probe(log,map,device,2);
    int cleanup=ahv_hardware_trial_cleanup();
    log("AHV_USB_CLOCK_TRIAL object=%d clock=%d cleanup=%d published=0 connected=0\n",object,clock,cleanup);
#ifndef AHV_USB_CLOCK_TRIAL_HOST_TEST
    log("AHV_USB_CLOCK_TRIAL_WAIT_FOR_WDOG volatile_writes_only=1\n");
    __asm__ volatile("cpsid if\n dsb sy":::"memory");
    for(;;)__asm__ volatile("wfi");
#endif
    return cleanup?cleanup:clock;
}
