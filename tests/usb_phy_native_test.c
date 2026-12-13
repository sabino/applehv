/* SPDX-License-Identifier: MIT */
/* Exact clock lease with synthetic PHY MMIO/IRQ; no hardware or Apple input. */
#include "phy_native.h"
#include "clock_native.h"
#include "transfers.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

_Alignas(4096) static uint32_t ccu[1024],usb[1024],pmu[1024];
static uint32_t saved_ccu[1024],saved_usb[1024],saved_pmu[1024],psr;
static unsigned depth,locks,unlocks,maps,devices,reads,writes,barriers,cables;
static unsigned bad_map,bad_device,unaligned_map,fail_read,fail_write,drop_write;
static unsigned fail_barrier,fail_cable,apply_failed_write,reenter;
static unsigned aliased_map,overflow_map;
static uint8_t present;
static uint32_t lock_irq(void)
{uint32_t token=psr;psr|=0x80u;++depth;++locks;assert(depth<=3);return token;}
static void unlock_irq(uint32_t token)
{assert(depth && (psr&0x80u));--depth;++unlocks;psr=token;}
uint32_t ahv_usb_clock_test_psr(void){return psr;}
uint32_t ahv_usb_clock_test_lock(void){return lock_irq();}
void ahv_usb_clock_test_unlock(uint32_t token){unlock_irq(token);}
uint32_t ahv_usb_phy_test_psr(void){return psr;}
uint32_t ahv_usb_phy_test_lock(void){return lock_irq();}
void ahv_usb_phy_test_unlock(uint32_t token){unlock_irq(token);}
/* Clock native's separate observation entry is never invoked by PHY binding. */
int ahv_usb_musb_observe(AhvUsbPrint log,AhvUsbMapIO map,AhvUsbMapDevice device)
{(void)log;(void)map;(void)device;assert(0);return AHV_USB_UNSUPPORTED;}
static uintptr_t map_page(uintptr_t physical,uint32_t bytes)
{
    assert(bytes==4096 && !depth);++maps;
    assert(physical==0x01c20000u || physical==0x01c19000u || physical==0x01c1a000u);
    if(maps==bad_map)return 0;
    if(maps==overflow_map)return UINTPTR_MAX-4095u;
    if(maps==aliased_map)return (uintptr_t)usb;
    uintptr_t va=(uintptr_t)(physical==0x01c20000u?ccu:
                             physical==0x01c19000u?usb:pmu);
    return va+(maps==unaligned_map?4u:0u);
}
static uintptr_t map_device(uintptr_t va,uintptr_t physical,uintptr_t end,uint32_t flags)
{
    assert(end==physical+4096u && flags==3 && !depth);++devices;
    return va+4096u-(devices==bad_device?4u:0u);
}
static unsigned reg(uintptr_t address)
{
    /* Any PHYCTL, FIFO, softconnect, host/passby or PHY1 access fails here. */
    if(address==(uintptr_t)usb+0x400u)return 0;
    if(address==(uintptr_t)usb+0x420u)return 1;
    if(address==(uintptr_t)pmu+0x810u)return 2;
    assert(0);return 0;
}
int ahv_usb_phy_test_read(uintptr_t address,uint32_t *value)
{
    assert(depth && (psr&0x80u));(void)reg(address);++reads;
    if(reads==fail_read) {*value=0xdeadbeefu;return AHV_USB_IO;}
    *value=*(uint32_t *)address;return 0;
}
int ahv_usb_phy_test_write(uintptr_t address,uint32_t value)
{
    assert(depth && (psr&0x80u));unsigned i=reg(address);++writes;
    uint32_t before=*(uint32_t *)address,allowed=i==0?0x3f000u:(i==1?1u:2u);
    uint32_t noncontrol=i==0?0x7f000070u:0u;
    assert(!((before^value)&~(allowed|noncontrol)) && !(value&noncontrol));
    if(i==0 && (value&0x3000u)==0x3000u)assert(present==1u);
    unsigned failed=writes==fail_write;
    if((!failed || apply_failed_write) && writes!=drop_write)
        *(uint32_t *)address=(value&~noncontrol)|(before&noncontrol);
    return failed?AHV_USB_IO:0;
}
int ahv_usb_phy_test_barrier(void)
{assert(depth && (psr&0x80u));++barriers;return barriers==fail_barrier?AHV_USB_IO:0;}
static int cable(uint8_t *value)
{
    assert(depth && (psr&0x80u));++cables;
    /* The proven RSB read's nested exclusion restores an already masked caller. */
    uint32_t token=lock_irq();unlock_irq(token);assert(psr&0x80u);
    if(reenter) {
        unsigned before=reads+writes;
        assert(ahv_usb_phy_native_verify()==AHV_USB_BUSY);
        assert(ahv_usb_phy_native_verify_hardware()==AHV_USB_BUSY);
        assert(ahv_usb_phy_native_cleanup()==AHV_USB_BUSY);
        assert(reads+writes==before);
    }
    if(cables==fail_cable) {*value=1;return AHV_USB_IO;}
    *value=present;return 0;
}
static void clear_faults(void)
{
    bad_map=bad_device=unaligned_map=fail_read=fail_write=drop_write=0;
    aliased_map=overflow_map=0;
    fail_barrier=fail_cable=apply_failed_write=reenter=0;
}
static void reset(void)
{
    assert(!depth && !ahv_usb_phy_native_report()->owned &&
           !ahv_usb_phy_native_report()->uncertain);
    assert(!ahv_usb_phy_native_cleanup());assert(!ahv_usb_clock_native_cleanup());
    for(unsigned i=0;i<1024;++i) {ccu[i]=0;usb[i]=0;pmu[i]=0;}
    ccu[0x60/4]=ccu[0x2c0/4]=0x4742u;
    usb[0x400/4]=0x430004ffu;usb[0x410/4]=2u;usb[0x420/4]=0xa0u;
    pmu[0x800/4]=0x701u;pmu[0x810/4]=0x20a2u;
    memcpy(saved_ccu,ccu,sizeof(ccu));memcpy(saved_usb,usb,sizeof(usb));
    memcpy(saved_pmu,pmu,sizeof(pmu));
    psr=0x13;depth=locks=unlocks=maps=devices=reads=writes=barriers=cables=0;
    present=1;clear_faults();
}
static void ready_clock(void)
{
    assert(!ahv_usb_clock_native_acquire(map_page,map_device));
    assert(!ahv_usb_clock_native_verify() && !depth && psr==0x13);
    maps=devices=0;
}
static void restored_phy(void)
{
    const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
    assert(r->abi_version==1 && r->bytes==sizeof(*r));
    assert(!r->owned && !r->uncertain && !r->active && !r->cleanup_error);
    assert(!memcmp(saved_usb,usb,sizeof(usb)) && !memcmp(saved_pmu,pmu,sizeof(pmu)));
    assert(!depth && locks==unlocks);
}
static void release_clock(void)
{
    assert(!ahv_usb_clock_native_cleanup());assert(!memcmp(saved_ccu,ccu,sizeof(ccu)));
    assert(!depth && locks==unlocks);
}
static void ordinary_and_adopted_cycles(void)
{
    for(unsigned adopted=0;adopted<2;++adopted) {
        reset();ready_clock();
        if(adopted) {
            usb[0x400/4]|=0x3f000u;usb[0x420/4]|=1u;pmu[0x810/4]&=~2u;
            memcpy(saved_usb,usb,sizeof(usb));memcpy(saved_pmu,pmu,sizeof(pmu));
        }
        reenter=1;
        assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
        const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
        assert(r->active && r->owned==(adopted?0u:15u) && !r->uncertain);
        assert(r->initial_valid==7u && r->latest_valid==7u && r->mapped_pages==3u);
        assert(r->initial[0]==saved_usb[0x400/4] && r->initial[1]==saved_usb[0x420/4]);
        assert(r->initial[2]==saved_pmu[0x810/4]);
        assert(maps==2 && devices==2 && psr==0x13 && !depth);
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_BUSY);
        assert(!ahv_usb_phy_native_verify());
        unsigned accesses=reads+writes;
        assert(ahv_usb_phy_native_report()==r && reads+writes==accesses);
        psr|=0x80u;assert(!ahv_usb_phy_native_verify());assert(psr==0x93u);
        assert(!ahv_usb_phy_native_verify_hardware());assert(psr==0x93u);
        assert(!ahv_usb_phy_native_cleanup());assert(psr==0x93u);
        restored_phy();if(adopted)assert(!writes);psr=0x13;release_clock();
    }
}
static void admission_and_mapping_failures(void)
{
    reset();assert(ahv_usb_phy_native_acquire(0,map_device,cable)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_native_acquire(map_page,0,cable)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_native_acquire(map_page,map_device,0)==AHV_USB_ARGUMENT);
    assert(!maps && !reads && !writes);
    assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_NOT_READY);
    assert(!maps && !reads && !writes);ready_clock();psr|=0x80u;
    assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_NOT_READY);
    assert(!maps && !reads && !writes);psr=0x13;release_clock();
    for(unsigned type=0;type<4;++type)for(unsigned at=1;at<=2;++at) {
        reset();ready_clock();
        if(type==0)bad_map=at;
        if(type==1)bad_device=at;
        if(type==2)unaligned_map=at;
        if(type==3)overflow_map=at;
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_NOT_READY);
        assert(!reads && !writes && !cables);assert(psr==0x13 && !depth);
        clear_faults();assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    }
    reset();ready_clock();aliased_map=2;
    assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_NOT_READY);
    assert(!reads && !writes && !cables);
    clear_faults();assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    for(unsigned absent=0;absent<3;++absent) {
        reset();ready_clock();present=(uint8_t)absent;
        if(absent==1)fail_cable=1;
        int error=absent==0?AHV_USB_NOT_READY:absent==1?AHV_USB_IO:AHV_USB_ARGUMENT;
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==error);
        assert(!reads && !writes);clear_faults();present=1;
        assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    }
}
static void callback_failures(void)
{
    reset();ready_clock();assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
    unsigned total_reads=reads,total_barriers=barriers,total_cables=cables;
    assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    for(unsigned type=0;type<3;++type) {
        unsigned total=type==0?total_reads:type==1?total_barriers:total_cables;
        for(unsigned at=1;at<=total;++at) {
            reset();ready_clock();
            if(type==0)fail_read=at;
            if(type==1)fail_barrier=at;
            if(type==2)fail_cable=at;
            assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_IO);
            assert(psr==0x13 && !depth);clear_faults();
            assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
        }
    }
    for(unsigned at=1;at<=4;++at)for(unsigned applied=0;applied<2;++applied) {
        reset();ready_clock();fail_write=at;apply_failed_write=applied;
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_IO);
        const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
        assert(r->owned && r->uncertain);
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_BUSY);
        clear_faults();assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    }
    for(unsigned at=1;at<=4;++at) {
        reset();ready_clock();drop_write=at;
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_IO);
        assert(ahv_usb_phy_native_report()->uncertain);clear_faults();
        assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    }
}
static void cleanup_claims_and_clock_loss(void)
{
    for(unsigned at=1;at<=4;++at)for(unsigned applied=0;applied<2;++applied) {
        reset();ready_clock();assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
        fail_write=writes+at;apply_failed_write=applied;
        assert(ahv_usb_phy_native_cleanup()==AHV_USB_IO);
        const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
        assert(r->owned && !(r->owned&(r->owned+1u)) && r->uncertain &&
               !r->active && r->cleanup_error==AHV_USB_IO);
        assert(ahv_usb_phy_native_acquire(map_page,map_device,cable)==AHV_USB_BUSY);
        clear_faults();assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    }
    reset();ready_clock();assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
    unsigned accessed=reads+writes;ccu[0x60/4]&=~0x800000u;
    assert(ahv_usb_phy_native_verify()==AHV_USB_BUSY);
    assert(ahv_usb_phy_native_verify_hardware()==AHV_USB_BUSY);
    assert(ahv_usb_phy_native_cleanup()==AHV_USB_BUSY);
    assert(reads+writes==accessed && ahv_usb_phy_native_report()->owned==15u);
    ccu[0x60/4]|=0x800000u;
    assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    reset();ready_clock();assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
    present=0;assert(ahv_usb_phy_native_verify()==AHV_USB_NOT_READY);
    unsigned observed=cables;
    assert(!ahv_usb_phy_native_verify_hardware() && cables==observed);
    assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
    reset();ready_clock();assert(!ahv_usb_phy_native_acquire(map_page,map_device,cable));
    fail_cable=cables+1u;observed=cables;
    assert(!ahv_usb_phy_native_verify_hardware() && cables==observed);
    assert(ahv_usb_phy_native_verify()==AHV_USB_IO);clear_faults();
    usb[0x420/4]^=1u;
    assert(ahv_usb_phy_native_verify_hardware()==AHV_USB_BUSY);
    assert(ahv_usb_phy_native_cleanup()==AHV_USB_BUSY && ahv_usb_phy_native_report()->owned==15u);
    usb[0x420/4]^=1u;
    assert(!ahv_usb_phy_native_cleanup());restored_phy();release_clock();
}
int main(void)
{
    ordinary_and_adopted_cycles();admission_and_mapping_failures();
    callback_failures();cleanup_claims_and_clock_loss();
    puts("SYNTHETIC_USB_PHY_NATIVE_PASS");return 0;
}
