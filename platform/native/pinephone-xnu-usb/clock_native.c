/* SPDX-License-Identifier: MIT */
/* Original native binding of the bounded CCU lease. Peripheral register
 * provenance and exclusive ownership boundary: 7e18-musb-peripheral-bringup. */
#include "clock_native.h"
#include "clock_lease.h"

static AhvUsbClockLease lease;
static uintptr_t ccu;
static unsigned running;
#ifdef AHV_USB_CLOCK_NATIVE_HOST_TEST
extern uint32_t ahv_usb_clock_test_lock(void);
extern void ahv_usb_clock_test_unlock(uint32_t);
extern uint32_t ahv_usb_clock_test_psr(void);
#else
static uint32_t ahv_usb_clock_test_psr(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v;}
static uint32_t ahv_usb_clock_test_lock(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr\n cpsid i":"=r"(v)::"memory");return v;}
static void ahv_usb_clock_test_unlock(uint32_t v)
{__asm__ volatile("dsb sy\n msr cpsr_c,%0"::"r"(v):"memory");}
#endif
static uint32_t enter(void *context)
{(void)context;return ahv_usb_clock_test_lock();}
static void leave(void *context,uint32_t v)
{(void)context;ahv_usb_clock_test_unlock(v);}
static int offset_valid(uint16_t offset)
{return offset==0x60 || offset==0xcc || offset==0x2c0;}
static int read_word(void *context,uint16_t offset,uint32_t *v)
{
    (void)context;
    if(!ccu || !v || !offset_valid(offset))return AHV_USB_ARGUMENT;
    *v=*(volatile uint32_t *)(ccu+offset);return 0;
}
static int write_word(void *context,uint16_t offset,uint32_t v)
{
    (void)context;
    if(!ccu || !offset_valid(offset))return AHV_USB_ARGUMENT;
    *(volatile uint32_t *)(ccu+offset)=v;
#ifndef AHV_USB_CLOCK_NATIVE_HOST_TEST
    __asm__ volatile("dsb sy":::"memory");
#endif
    return 0;
}
int ahv_usb_clock_native_cleanup(void)
{return ahv_usb_clock_dispose(&lease);}
int ahv_usb_clock_native_verify(void)
{return ahv_usb_clock_verify(&lease);}
int ahv_usb_clock_native_phy0_exclusive(void)
{
    /* Linux v6.12 sun50i-a64 CCU: EHCI0/1 and OHCI0/1 bus gates/resets
     * occupy 24/25/28/29. PHY1/HSIC resets and PHY1/HSIC/OHCI clocks are
     * independent consumers of the common analog calibration. Inspect only. */
    const uint32_t host=0x33000000u,other_phy=0x00030e06u;
    uint32_t token=ahv_usb_clock_test_lock(),live[3]={0};
    int rc=0;
    if(!ccu || running || !lease.active || lease.owned!=15u || lease.uncertain)
        rc=AHV_USB_NOT_READY;
    if(!rc && ((lease.saved[0]&host) || (lease.saved[2]&host) ||
       (lease.saved[1]&(other_phy|0x101u)) ||
       (lease.saved[0]&0x00800000u) || (lease.saved[2]&0x00800000u)))
        rc=AHV_USB_BUSY;
    const uint16_t offsets[3]={0x60,0xcc,0x2c0};
    for(unsigned i=0;i<3 && !rc;++i)rc=read_word(0,offsets[i],&live[i]);
    if(!rc && ((live[0]&host) || (live[2]&host) || (live[1]&other_phy) ||
       !(live[0]&0x00800000u) || !(live[2]&0x00800000u) ||
       (live[1]&0x101u)!=0x101u))rc=AHV_USB_BUSY;
    ahv_usb_clock_test_unlock(token);return rc;
}
int ahv_usb_clock_native_acquire(AhvUsbMapIO map,AhvUsbMapDevice device)
{
    if(!map || !device)return AHV_USB_ARGUMENT;
    if(running || lease.owned || lease.uncertain)return AHV_USB_BUSY;
    if(ahv_usb_clock_test_psr()&0x80u)return AHV_USB_NOT_READY;
    ccu=map(0x01c20000u,4096);
    if(!ccu || device(ccu,0x01c20000u,0x01c21000u,3)!=ccu+4096) {
        ccu=0;return AHV_USB_NOT_READY;
    }
    const AhvUsbClockOps ops={0,read_word,write_word,enter,leave};
    int rc=ahv_usb_clock_acquire(&lease,&ops);
    return rc?rc:ahv_usb_clock_native_verify();
}

int ahv_usb_clock_native_probe(AhvUsbPrint log,AhvUsbMapIO map,
                                AhvUsbMapDevice device,unsigned cycles)
{
    if(!log || !map || !device || !cycles || cycles>2)return AHV_USB_ARGUMENT;
    if(running || lease.owned || lease.uncertain)return AHV_USB_BUSY;
    if(ahv_usb_clock_test_psr()&0x80u)return AHV_USB_NOT_READY;
    running=1;
    ccu=map(0x01c20000u,4096);
    if(!ccu || device(ccu,0x01c20000u,0x01c21000u,3)!=ccu+4096) {
        ccu=0;running=0;return AHV_USB_NOT_READY;
    }
    const AhvUsbClockOps ops={0,read_word,write_word,enter,leave};
    int rc=0;
    for(unsigned i=0;i<cycles && !rc;++i) {
        uint32_t before[3],after[3];
        const uint16_t offsets[3]={0x60,0xcc,0x2c0};
        for(unsigned j=0;j<3;++j)read_word(0,offsets[j],&before[j]);
        int acquired=ahv_usb_clock_acquire(&lease,&ops);
        int verified=acquired?acquired:ahv_usb_clock_verify(&lease);
        int observed=verified?verified:ahv_usb_musb_observe(log,map,device);
        int cleanup=ahv_usb_clock_native_cleanup();
        for(unsigned j=0;j<3;++j)read_word(0,offsets[j],&after[j]);
        unsigned restored=before[0]==after[0] && before[1]==after[1] && before[2]==after[2];
        log("AHV_USB_CLOCK_NATIVE cycle=%u acquire=%d verify=%d observe=%d cleanup=%d owned=%u uncertain=%u before=%08x/%08x/%08x after=%08x/%08x/%08x restored=%u connected=0\n",
            i+1,acquired,verified,observed,cleanup,lease.owned,lease.uncertain,
            before[0],before[1],before[2],after[0],after[1],after[2],restored);
        rc=cleanup?cleanup:observed?observed:restored?0:AHV_USB_BUSY;
    }
    running=0;return rc;
}
