/* SPDX-License-Identifier: MIT */
/* Synthetic MMIO fixture. No Apple/device input. */
#include "native_probe.h"
#include "transfers.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
static uint32_t ccu[1024],usb[1024],saved_ccu[1024],saved_usb[1024];
static unsigned calls,logs,bad_map,bad_end;
static void logger(const char *format,...) { assert(format);++logs; }
static uintptr_t map(uintptr_t pa,uint32_t size)
{
    assert(size==4096);++calls;
    if(bad_map==calls)return 0;
    assert(pa==0x01c20000u || pa==0x01c19000u);
    return (uintptr_t)(pa==0x01c20000u?ccu:usb);
}
static uintptr_t device(uintptr_t va,uintptr_t first,uintptr_t end,uint32_t flags)
{ assert(end-first==4096 && flags==3);return va+4096-(bad_end==calls?4:0); }
static void reset(void)
{
    for(unsigned i=0;i<1024;++i) {ccu[i]=0x12345u*i;usb[i]=0x13579246u+i;}
    ccu[0x60/4]|=0x800000;ccu[0x2c0/4]|=0x800000;ccu[0xcc/4]|=0x101;
    memcpy(saved_ccu,ccu,sizeof(ccu));memcpy(saved_usb,usb,sizeof(usb));
    calls=logs=bad_map=bad_end=0;
}
static void unchanged(void)
{assert(!memcmp(saved_ccu,ccu,sizeof(ccu)) && !memcmp(saved_usb,usb,sizeof(usb)));}
int main(void)
{
    reset();assert(ahv_usb_musb_observe(0,map,device)==AHV_USB_ARGUMENT);assert(!calls);
    assert(!ahv_usb_musb_observe(logger,map,device));assert(calls==2 && logs==4);unchanged();
    for(unsigned i=1;i<=2;++i) {
        reset();bad_map=i;
        assert(ahv_usb_musb_observe(logger,map,device)==AHV_USB_NOT_READY);
        assert(calls==i);unchanged();
        reset();bad_end=i;
        assert(ahv_usb_musb_observe(logger,map,device)==AHV_USB_NOT_READY);
        assert(calls==i);unchanged();
    }
    for(unsigned i=0;i<4;++i) {
        reset();unsigned at=i==0?0x60:i==1?0x2c0:0xcc;
        ccu[at/4]&=~(i<2?0x800000u:i==2?0x100u:1u);
        memcpy(saved_ccu,ccu,sizeof(ccu));
        assert(ahv_usb_musb_observe(logger,map,device)==AHV_USB_NOT_READY);
        assert(calls==1 && logs==3);unchanged();
    }
    puts("SYNTHETIC_MUSB_OBSERVE_PASS");return 0;
}
