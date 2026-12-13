/* SPDX-License-Identifier: MIT */
/* Synthetic memory/IRQ fixture, no device or Apple input. */
#include "clock_native.h"
#include "transfers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t ccu[1024],usb[1024],saved[1024],psr;
static unsigned calls,locks,locked,bad_map,bad_end;
uint32_t ahv_usb_clock_test_psr(void){return psr;}
uint32_t ahv_usb_clock_test_lock(void)
{assert(!locked);locked=1;++locks;uint32_t before=psr;psr|=0x80;return before;}
void ahv_usb_clock_test_unlock(uint32_t token)
{assert(locked);locked=0;psr=token;}
static void log_message(const char *format,...){assert(format);}
static uintptr_t map(uintptr_t pa,uint32_t bytes)
{
    assert(bytes==4096);++calls;
    if(calls==bad_map)return 0;
    assert(pa==0x01c20000 || pa==0x01c19000);
    return (uintptr_t)(pa==0x01c20000?ccu:usb);
}
static uintptr_t device(uintptr_t va,uintptr_t pa,uintptr_t end,uint32_t flags)
{assert(end-pa==4096 && flags==3);return va+4096-(calls==bad_end?4:0);}
static void reset(void)
{
    memset(ccu,0,sizeof(ccu));memset(usb,0,sizeof(usb));
    ccu[0x60/4]=ccu[0x2c0/4]=0x4742;
    memcpy(saved,ccu,sizeof(ccu));
    psr=calls=locks=locked=bad_map=bad_end=0;
}
static void unchanged(void)
{assert(!memcmp(saved,ccu,sizeof(ccu)) && !locked);assert(!ahv_usb_clock_native_cleanup());}
int main(void)
{
    reset();assert(ahv_usb_clock_native_probe(0,map,device,2)==AHV_USB_ARGUMENT);
    assert(ahv_usb_clock_native_probe(log_message,map,device,3)==AHV_USB_ARGUMENT);
    assert(!calls);
    psr=0x80;assert(ahv_usb_clock_native_probe(log_message,map,device,2)==AHV_USB_NOT_READY);assert(!calls);
    reset();assert(!ahv_usb_clock_native_probe(log_message,map,device,2));
    assert(calls==5 && locks==6);unchanged();
    for(unsigned fail=1;fail<=3;++fail) {
        reset();bad_map=fail;
        assert(ahv_usb_clock_native_probe(log_message,map,device,2)==AHV_USB_NOT_READY);unchanged();
        reset();bad_end=fail;
        assert(ahv_usb_clock_native_probe(log_message,map,device,2)==AHV_USB_NOT_READY);unchanged();
    }
    reset();ccu[0x60/4]|=0x1000000;memcpy(saved,ccu,sizeof(ccu));
    assert(ahv_usb_clock_native_probe(log_message,map,device,2)==AHV_USB_BUSY);
    assert(calls==1);unchanged();
    reset();assert(!ahv_usb_clock_native_probe(log_message,map,device,1));unchanged();
    reset();assert(ahv_usb_clock_native_acquire(0,device)==AHV_USB_ARGUMENT);
    assert(ahv_usb_clock_native_verify()==AHV_USB_NOT_READY);
    assert(!ahv_usb_clock_native_acquire(map,device));
    assert(!ahv_usb_clock_native_verify());
    uint32_t current[1024];memcpy(current,ccu,sizeof(current));
    assert(!ahv_usb_clock_native_phy0_exclusive());
    assert(!memcmp(current,ccu,sizeof(current)) && !locked && !psr);
    psr=0x93;assert(!ahv_usb_clock_native_phy0_exclusive());
    assert(psr==0x93 && !locked);psr=0;
    const unsigned other_bits[]={1,2,9,10,11,16,17};
    for(unsigned i=0;i<sizeof(other_bits)/sizeof(other_bits[0]);++i) {
        ccu[0xcc/4]|=1u<<other_bits[i];memcpy(current,ccu,sizeof(current));
        assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_BUSY);
        assert(!memcmp(current,ccu,sizeof(current)) && !locked);
        ccu[0xcc/4]&=~(1u<<other_bits[i]);
    }
    const unsigned host_bits[]={24,25,28,29};
    for(unsigned reg=0;reg<2;++reg)for(unsigned i=0;i<4;++i) {
        unsigned at=(reg?0x2c0u:0x60u)/4;
        ccu[at]|=1u<<host_bits[i];memcpy(current,ccu,sizeof(current));
        assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_BUSY);
        assert(!memcmp(current,ccu,sizeof(current)) && !locked);
        ccu[at]&=~(1u<<host_bits[i]);
    }
    ccu[0xcc/4]&=~1u;memcpy(current,ccu,sizeof(current));
    assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_BUSY);
    assert(!memcmp(current,ccu,sizeof(current)));ccu[0xcc/4]|=1u;
    assert((ccu[0x60/4]&0x800000u) && (ccu[0xcc/4]&0x101u)==0x101u);
    assert(ahv_usb_clock_native_acquire(map,device)==AHV_USB_BUSY);
    assert(ahv_usb_clock_native_probe(log_message,map,device,1)==AHV_USB_BUSY);
    assert(!ahv_usb_clock_native_cleanup());unchanged();
    assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_NOT_READY);
    /* A previously enabled independent PHY cannot be adopted by clearing
     * someone else's live field later. The original lease still records it. */
    for(unsigned i=0;i<sizeof(other_bits)/sizeof(other_bits[0]);++i) {
        reset();ccu[0xcc/4]|=1u<<other_bits[i];memcpy(saved,ccu,sizeof(ccu));
        int rc=ahv_usb_clock_native_acquire(map,device);
        if(rc==AHV_USB_BUSY){unchanged();continue;}
        assert(!rc);ccu[0xcc/4]&=~(1u<<other_bits[i]);
        memcpy(current,ccu,sizeof(current));
        assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_BUSY);
        assert(!memcmp(current,ccu,sizeof(current)));
        ccu[0xcc/4]|=1u<<other_bits[i];assert(!ahv_usb_clock_native_cleanup());unchanged();
    }
    for(unsigned reg=0;reg<2;++reg)for(unsigned i=0;i<4;++i) {
        reset();unsigned at=(reg?0x2c0u:0x60u)/4;
        ccu[at]|=1u<<host_bits[i];memcpy(saved,ccu,sizeof(ccu));
        int rc=ahv_usb_clock_native_acquire(map,device);
        if(rc==AHV_USB_BUSY){unchanged();continue;}
        assert(!rc);ccu[at]&=~(1u<<host_bits[i]);memcpy(current,ccu,sizeof(current));
        assert(ahv_usb_clock_native_phy0_exclusive()==AHV_USB_BUSY);
        assert(!memcmp(current,ccu,sizeof(current)));
        ccu[at]|=1u<<host_bits[i];assert(!ahv_usb_clock_native_cleanup());unchanged();
    }
    reset();bad_end=1;
    assert(ahv_usb_clock_native_acquire(map,device)==AHV_USB_NOT_READY);unchanged();
    reset();psr=0x80;
    assert(ahv_usb_clock_native_acquire(map,device)==AHV_USB_NOT_READY);assert(!calls);
    puts("SYNTHETIC_USB_CLOCK_NATIVE_PASS");return 0;
}
