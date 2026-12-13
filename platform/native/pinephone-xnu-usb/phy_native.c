/* SPDX-License-Identifier: MIT */
/* Original native binding; exact register provenance in usb-phy0-lease.md. */
#include "phy_native.h"
#include "phy_lease.h"
#include "clock_native.h"

static AhvUsbPhyLease lease;
static uintptr_t phy_page,pmu_page;
static AhvUsbPhyCableRead cable_read;
static unsigned running;
static AhvUsbPhyNativeReport report={.abi_version=1,.bytes=sizeof(report)};
#ifdef AHV_USB_PHY_NATIVE_HOST_TEST
extern uint32_t ahv_usb_phy_test_psr(void);
extern uint32_t ahv_usb_phy_test_lock(void);
extern void ahv_usb_phy_test_unlock(uint32_t);
extern int ahv_usb_phy_test_read(uintptr_t,uint32_t *);
extern int ahv_usb_phy_test_write(uintptr_t,uint32_t);
extern int ahv_usb_phy_test_barrier(void);
#else
static uint32_t ahv_usb_phy_test_psr(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v;}
static uint32_t ahv_usb_phy_test_lock(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr\n cpsid i":"=r"(v)::"memory");return v;}
static void ahv_usb_phy_test_unlock(uint32_t v)
{__asm__ volatile("dsb sy\n msr cpsr_c,%0"::"r"(v):"memory");}
static int ahv_usb_phy_test_read(uintptr_t address,uint32_t *value)
{*value=*(volatile uint32_t *)address;return 0;}
static int ahv_usb_phy_test_write(uintptr_t address,uint32_t value)
{*(volatile uint32_t *)address=value;return 0;}
static int ahv_usb_phy_test_barrier(void)
{__asm__ volatile("dsb sy":::"memory");return 0;}
#endif
static uint32_t enter(void *context)
{(void)context;return ahv_usb_phy_test_lock();}
static void leave(void *context,uint32_t token)
{(void)context;ahv_usb_phy_test_unlock(token);}
static uintptr_t register_address(uint8_t reg)
{
    if(!phy_page || !pmu_page)return 0;
    if(reg==AHV_USB_PHY_ISCR)return phy_page+0x400u;
    if(reg==AHV_USB_PHY_ROUTE)return phy_page+0x420u;
    if(reg==AHV_USB_PHY_PMU0)return pmu_page+0x810u;
    return 0;
}
static int read_word(void *context,uint8_t reg,uint32_t *value)
{
    (void)context;uintptr_t address=register_address(reg);
    if(!address || !value)return AHV_USB_ARGUMENT;
    ++report.reads;
    int rc=ahv_usb_phy_test_read(address,value);
    if(!rc) {
        uint32_t bit=1u<<reg;
        if(!(report.initial_valid&bit)) {report.initial[reg]=*value;report.initial_valid|=bit;}
        report.latest[reg]=*value;report.latest_valid|=bit;
    }
    return rc;
}
static int write_word(void *context,uint8_t reg,uint32_t value)
{
    (void)context;uintptr_t address=register_address(reg);
    if(!address)return AHV_USB_ARGUMENT;
    ++report.writes;return ahv_usb_phy_test_write(address,value);
}
static int barrier(void *context)
{(void)context;++report.barriers;return ahv_usb_phy_test_barrier();}
static int clock_ready(void *context)
{(void)context;return ahv_usb_clock_native_verify();}
static int external_cable(void *context,uint8_t *present)
{(void)context;return cable_read?cable_read(present):AHV_USB_NOT_READY;}
static void reset_report(void)
{
    report.abi_version=1;report.bytes=sizeof(report);report.mapped_pages=0;
    report.initial_valid=0;report.latest_valid=0;
    for(unsigned i=0;i<3;++i) {report.initial[i]=0;report.latest[i]=0;}
    report.reads=0;report.writes=0;report.barriers=0;
    report.owned=0;report.uncertain=0;report.active=0;
    report.error=0;report.cleanup_error=0;
}
static int begin(unsigned acquiring)
{
    uint32_t token=ahv_usb_phy_test_lock();
    int rc=(running || (acquiring && (lease.active || lease.owned || lease.uncertain)))?
        AHV_USB_BUSY:0;
    if(!rc)running=1;
    ahv_usb_phy_test_unlock(token);return rc;
}
static int finish(int rc)
{
    uint32_t token=ahv_usb_phy_test_lock();
    report.owned=lease.owned;report.uncertain=lease.uncertain;report.active=lease.active;
    report.error=rc;report.cleanup_error=lease.cleanup_error;
    running=0;ahv_usb_phy_test_unlock(token);return rc;
}
static uintptr_t admit_page(AhvUsbMapIO map,AhvUsbMapDevice device,uintptr_t physical)
{
    uintptr_t va=map(physical,4096);
    if(!va || (va&4095u) || va>UINTPTR_MAX-4096u)return 0;
    return device(va,physical,physical+4096u,3)==va+4096u?va:0;
}
int ahv_usb_phy_native_acquire(AhvUsbMapIO map,AhvUsbMapDevice device,
                                AhvUsbPhyCableRead measured_cable)
{
    if(!map || !device || !measured_cable)return AHV_USB_ARGUMENT;
    if(ahv_usb_phy_test_psr()&0x80u)return AHV_USB_NOT_READY;
    int rc=begin(1);if(rc)return rc;
    reset_report();
    rc=ahv_usb_clock_native_verify();if(rc)return finish(rc);
    uintptr_t phy=admit_page(map,device,0x01c19000u);
    if(!phy)return finish(AHV_USB_NOT_READY);
    report.mapped_pages|=1u;
    uintptr_t pmu=admit_page(map,device,0x01c1a000u);
    if(!pmu || pmu==phy)return finish(AHV_USB_NOT_READY);
    report.mapped_pages|=2u;
    phy_page=phy;pmu_page=pmu;cable_read=measured_cable;
    const AhvUsbPhyOps ops={0,read_word,write_word,barrier,enter,leave,
                           clock_ready,external_cable};
    rc=ahv_usb_phy_acquire(&lease,&ops);
    if(!rc)rc=ahv_usb_phy_verify(&lease);
    return finish(rc);
}
int ahv_usb_phy_native_verify(void)
{
    int rc=begin(0);if(rc)return rc;
    return finish(ahv_usb_phy_verify(&lease));
}
int ahv_usb_phy_native_verify_hardware(void)
{
    int rc=begin(0);if(rc)return rc;
    return finish(ahv_usb_phy_verify_hardware(&lease));
}
int ahv_usb_phy_native_cleanup(void)
{
    int rc=begin(0);if(rc)return rc;
    rc=ahv_usb_phy_dispose(&lease);
    /* Actual io_map allocations persist; clear only our access capability once
     * every restoration claim has been discharged. */
    if(!rc && !lease.owned && !lease.uncertain && !lease.active) {
        phy_page=0;pmu_page=0;cable_read=0;
    }
    return finish(rc);
}
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void)
{return &report;}
