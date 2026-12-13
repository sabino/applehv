/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "phy_lease.h"

typedef struct {
    uint32_t words[3];
    unsigned reads,writes,barriers,clocks,cables,enters,leaves,depth;
    unsigned fail_read,fail_write,drop_write,fail_barrier,fail_clock,fail_cable;
    unsigned cable_lost_at;
    int apply_failed_write;
    uint8_t clock_present,cable_present;
    uint8_t order[16];
} Fixture;
static const uint8_t step_regs[4]={2,1,0,0};
static const uint32_t masks[4]={2u,1u,0x3c000u,0x3000u};
static const uint32_t desired[4]={0u,1u,0x3c000u,0x3000u};
static Fixture initial(void)
{
    /* Read-only status, every sticky change flag, unrelated clock-source/IRQ
     * controls, route bits and PMU bits must survive both directions. */
    return (Fixture){.words={0x430004ffu,0xa0u,0x20a2u},
                     .clock_present=1,.cable_present=1};
}
static int read_word(void *context,uint8_t reg,uint32_t *value)
{
    Fixture *f=context;assert(f->depth==1 && reg<3);++f->reads;
    if(f->reads==f->fail_read) {*value=0xdeadbeef;return AHV_USB_IO;}
    *value=f->words[reg];return 0;
}
static int write_word(void *context,uint8_t reg,uint32_t value)
{
    Fixture *f=context;assert(f->depth==1 && reg<3);
    uint32_t allowed=reg==0?0x3f000u:(reg==1?1u:2u);
    uint32_t noncontrol=reg==0?0x7f000070u:0u;
    assert(!((value^f->words[reg])&~(allowed|noncontrol)));
    assert(!(value&noncontrol)); /* No sticky flag acknowledgements. */
    if(reg==0 && (value&0x3000u)==0x3000u)assert(f->cable_present);
    assert(f->writes<16);f->order[f->writes++]=reg;
    int failure=f->writes==f->fail_write;
    if((!failure || f->apply_failed_write) && f->writes!=f->drop_write) {
        uint32_t status=f->words[reg]&noncontrol;
        /* The fake models real read-only status plus W1C change flags. */
        f->words[reg]=(value&~noncontrol)|status;
    }
    return failure?AHV_USB_IO:0;
}
static int barrier(void *context)
{
    Fixture *f=context;assert(f->depth==1);++f->barriers;
    return f->barriers==f->fail_barrier?AHV_USB_IO:0;
}
static uint32_t enter(void *context)
{
    Fixture *f=context;assert(!f->depth);++f->depth;++f->enters;return 0x12345678u;
}
static void leave(void *context,uint32_t token)
{
    Fixture *f=context;assert(f->depth==1 && token==0x12345678u);
    --f->depth;++f->leaves;
}
static int clock_ready(void *context)
{
    Fixture *f=context;assert(f->depth==1);++f->clocks;
    if(f->clocks==f->fail_clock)return AHV_USB_IO;
    return f->clock_present?0:AHV_USB_NOT_READY;
}
static int external_cable(void *context,uint8_t *present)
{
    Fixture *f=context;assert(f->depth==1);++f->cables;
    if(f->cables==f->fail_cable) {*present=1;return AHV_USB_IO;}
    if(f->cables==f->cable_lost_at)f->cable_present=0;
    *present=f->cable_present;return 0;
}
static AhvUsbPhyOps ops(Fixture *f)
{
    return (AhvUsbPhyOps){f,read_word,write_word,barrier,enter,leave,
                         clock_ready,external_cable};
}
static void balanced(const Fixture *f)
{assert(!f->depth && f->enters==f->leaves);}
static void restored(const Fixture *f,const AhvUsbPhyLease *s,const uint32_t before[3])
{
    assert(!memcmp(f->words,before,sizeof(f->words)));
    assert(!s->owned && !s->uncertain && !s->active && !s->cleanup_error);
    balanced(f);
}
static void ordinary_cycles(void)
{
    Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
    const uint8_t order[]={2,1,0,0,0,0,1,2};
    for(unsigned cycle=0;cycle<2;++cycle) {
        f.writes=0;assert(!ahv_usb_phy_acquire(&s,&o));
        assert(s.active && s.owned==15u && !s.uncertain);
        assert(!ahv_usb_phy_verify(&s));
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_BUSY);
        /* Changes outside our masks and live status survive cleanup. */
        f.words[0]^=0x04000000u;f.words[0]|=0x00100000u;
        f.words[1]|=0x200u;f.words[2]|=0x8000u;
        uint32_t before[3];for(unsigned i=0;i<3;++i)before[i]=f.words[i];
        for(unsigned i=0;i<4;++i)
            before[step_regs[i]]=(before[step_regs[i]]&~masks[i])|
                                (s.saved[step_regs[i]]&masks[i]);
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
        assert(f.writes==8 && !memcmp(f.order,order,sizeof(order)));
        assert(!ahv_usb_phy_dispose(&s));
        assert(ahv_usb_phy_verify(&s)==AHV_USB_NOT_READY);
    }
}
static void inherited_adoption(void)
{
    /* Every combination of wholly ready fields is adopted without rewriting
     * that field; only normalized fields are restored, preserving the loader. */
    for(unsigned adopted=0;adopted<16;++adopted) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        for(unsigned i=0;i<4;++i)if(adopted&(1u<<i))
            f.words[step_regs[i]]=(f.words[step_regs[i]]&~masks[i])|desired[i];
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        assert(!ahv_usb_phy_acquire(&s,&o));assert(s.owned==(15u^adopted));
        assert(!ahv_usb_phy_verify(&s));unsigned writes=f.writes;
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
        assert(f.writes==writes*2u);
        if(adopted==15u)assert(!f.writes);
    }
    /* The captured ISCR/route pair is admissible; PMU0 itself was not captured
     * on hardware. Test both hypothetical PMU SIDDQ values without claiming a
     * physical observation for either. */
    for(unsigned siddq=0;siddq<2;++siddq) {
        Fixture f=initial();f.words[0]=0x40000000u;f.words[1]=1;
        f.words[2]=siddq?2u:0u;
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(!ahv_usb_phy_acquire(&s,&o));assert(!(s.owned&2u));
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
    }
}
static void role_and_admission_conflicts(void)
{
    for(unsigned shift=12;shift<=14;shift+=2)for(unsigned role=1;role<3;++role) {
        Fixture f=initial();f.words[0]|=role<<shift;
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_BUSY && !f.writes);
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
    }
    for(unsigned kind=0;kind<3;++kind) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        if(kind==0)f.clock_present=0;
        if(kind==1)f.cable_present=0;
        if(kind==2)f.cable_present=2;
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        int expected=kind==2?AHV_USB_ARGUMENT:AHV_USB_NOT_READY;
        assert(ahv_usb_phy_acquire(&s,&o)==expected && !f.writes && !f.reads);
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
    }
    for(unsigned step=0;step<4;++step) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(!ahv_usb_phy_acquire(&s,&o));unsigned writes=f.writes;
        f.words[step_regs[step]]^=masks[step];
        assert(ahv_usb_phy_verify(&s)==AHV_USB_BUSY);
        assert(ahv_usb_phy_dispose(&s)==AHV_USB_BUSY && s.owned==15u);
        assert(f.writes==writes && !s.active);
        f.words[step_regs[step]]^=masks[step];
        assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
}
static void cable_loss_and_clock_loss(void)
{
    Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
    assert(!ahv_usb_phy_acquire(&s,&o));f.cable_present=0;
    assert(ahv_usb_phy_verify(&s)==AHV_USB_NOT_READY);
    unsigned cables=f.cables;
    assert(!ahv_usb_phy_verify_hardware(&s) && f.cables==cables);
    /* An unforced baseline can safely be restored without cable present. */
    assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
    restored(&f,&s,original.words);
    f=initial();o=ops(&f);assert(!ahv_usb_phy_acquire(&s,&o));
    f.clock_present=0;unsigned writes=f.writes;
    assert(ahv_usb_phy_verify_hardware(&s)==AHV_USB_NOT_READY);
    assert(ahv_usb_phy_dispose(&s)==AHV_USB_NOT_READY && s.owned==15u);
    assert(f.writes==writes);f.clock_present=1;
    assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,original.words);
    /* Inherited forced VBUS is never reasserted by a control write once the
     * independent sensor says absent; leave ownership for explicit recovery. */
    f=initial();f.words[0]|=0x3000u;o=ops(&f);
    uint32_t before[3];memcpy(before,f.words,sizeof(before));
    assert(!ahv_usb_phy_acquire(&s,&o));f.cable_present=0;writes=f.writes;
    assert(ahv_usb_phy_dispose(&s)==AHV_USB_NOT_READY && s.owned==7u);
    assert(f.writes==writes);f.cable_present=1;
    assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
    for(unsigned at=1;at<=7;++at) {
        f=initial();f.cable_lost_at=at;o=ops(&f);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_NOT_READY && !s.active);
        /* The final admission may discover unplug after a measured-present
         * write; ownership then permits withdrawing the previously forced bit. */
        if(at<7u)assert(!(f.words[0]&0x3000u));
        assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,original.words);
    }
}
static void set_fault(Fixture *f,unsigned type,unsigned at)
{
    if(type==0)f->fail_read=at;
    if(type==1)f->fail_barrier=at;
    if(type==2)f->fail_clock=at;
    if(type==3)f->fail_cable=at;
}
static unsigned count(const Fixture *f,unsigned type)
{return type==0?f->reads:(type==1?f->barriers:(type==2?f->clocks:f->cables));}
static void clear_faults(Fixture *f)
{f->fail_read=0;f->fail_barrier=0;f->fail_clock=0;f->fail_cable=0;}
static void startup_faults(void)
{
    Fixture baseline=initial();AhvUsbPhyLease ready={0};AhvUsbPhyOps b=ops(&baseline);
    assert(!ahv_usb_phy_acquire(&ready,&b));
    for(unsigned type=0;type<4;++type)for(unsigned at=1;at<=count(&baseline,type);++at) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        set_fault(&f,type,at);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_IO && !s.active);
        balanced(&f);clear_faults(&f);
        assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
    for(unsigned at=1;at<=4;++at)for(unsigned applied=0;applied<2;++applied) {
        Fixture f=initial();f.fail_write=at;f.apply_failed_write=(int)applied;
        AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_IO && s.owned && s.uncertain);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_BUSY);
        f.fail_write=0;assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
    for(unsigned at=1;at<=4;++at) {
        Fixture f=initial();f.drop_write=at;AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_IO && s.uncertain);
        f.drop_write=0;assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
}
static void cleanup_faults(void)
{
    Fixture baseline=initial();AhvUsbPhyLease ready={0};AhvUsbPhyOps b=ops(&baseline);
    assert(!ahv_usb_phy_acquire(&ready,&b));Fixture start=baseline;
    assert(!ahv_usb_phy_dispose(&ready));
    for(unsigned type=0;type<4;++type)
        for(unsigned at=1;at<=count(&baseline,type)-count(&start,type);++at) {
            Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
            assert(!ahv_usb_phy_acquire(&s,&o));set_fault(&f,type,count(&f,type)+at);
            assert(ahv_usb_phy_dispose(&s)==AHV_USB_IO && s.owned && !s.active);
            assert(!(s.owned&(s.owned+1u)));balanced(&f);clear_faults(&f);
            assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
            restored(&f,&s,original.words);
        }
    for(unsigned at=1;at<=4;++at)for(unsigned applied=0;applied<2;++applied) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(!ahv_usb_phy_acquire(&s,&o));f.fail_write=f.writes+at;
        f.apply_failed_write=(int)applied;
        assert(ahv_usb_phy_dispose(&s)==AHV_USB_IO && s.owned && s.uncertain);
        assert(!(s.owned&(s.owned+1u)) && !s.active);balanced(&f);
        assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_BUSY);f.fail_write=0;
        assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
    for(unsigned at=1;at<=4;++at) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(!ahv_usb_phy_acquire(&s,&o));f.drop_write=f.writes+at;
        assert(ahv_usb_phy_dispose(&s)==AHV_USB_IO && s.uncertain && s.owned);
        assert(!(s.owned&(s.owned+1u)));f.drop_write=0;
        assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
    /* Failed grouped-field readback does not grant authority over a third
     * state that may belong to a concurrent owner. */
    Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
    f.fail_write=3;f.apply_failed_write=1;
    assert(ahv_usb_phy_acquire(&s,&o)==AHV_USB_IO);
    f.words[0]=(f.words[0]&~0x3c000u)|0x10000u;f.fail_write=0;
    unsigned writes=f.writes;
    assert(ahv_usb_phy_dispose(&s)==AHV_USB_BUSY && s.uncertain && s.owned==7u);
    assert(f.writes==writes);f.words[0]|=0x2c000u;
    assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
    restored(&f,&s,original.words);
}
static void verify_faults_and_adopted_conflict(void)
{
    for(unsigned type=0;type<4;++type) {
        Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
        assert(!ahv_usb_phy_acquire(&s,&o));unsigned writes=f.writes;
        set_fault(&f,type,count(&f,type)+1u);
        assert(ahv_usb_phy_verify(&s)==AHV_USB_IO && s.owned==15u);
        assert(f.writes==writes);balanced(&f);clear_faults(&f);
        assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
    Fixture f=initial();f.words[2]&=~2u;
    uint32_t before[3];memcpy(before,f.words,sizeof(before));
    AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
    assert(!ahv_usb_phy_acquire(&s,&o) && s.owned==14u);
    f.words[2]|=2u;unsigned writes=f.writes;
    assert(ahv_usb_phy_verify(&s)==AHV_USB_BUSY);
    assert(ahv_usb_phy_dispose(&s)==AHV_USB_BUSY && s.owned==14u);
    assert(f.writes==writes);f.words[2]&=~2u;
    assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
    f=initial();o=ops(&f);assert(!ahv_usb_phy_acquire(&s,&o));
    f.fail_cable=f.cables+1u;unsigned cables=f.cables;
    assert(!ahv_usb_phy_verify_hardware(&s) && f.cables==cables);
    assert(ahv_usb_phy_verify(&s)==AHV_USB_IO);f.fail_cable=0;
    f.words[1]^=1u;
    assert(ahv_usb_phy_verify_hardware(&s)==AHV_USB_BUSY);f.words[1]^=1u;
    assert(!ahv_usb_phy_dispose(&s));const Fixture original=initial();
    restored(&f,&s,original.words);
    /* A sensor error never becomes a synthetic cable-present answer. */
    f=initial();f.words[0]|=0x3000u;o=ops(&f);
    memcpy(before,f.words,sizeof(before));assert(!ahv_usb_phy_acquire(&s,&o));
    f.fail_cable=f.cables+1u;writes=f.writes;
    assert(ahv_usb_phy_dispose(&s)==AHV_USB_IO && s.owned==7u);
    assert(f.writes==writes);f.fail_cable=0;
    assert(!ahv_usb_phy_dispose(&s));restored(&f,&s,before);
}
static void argument_checks(void)
{
    Fixture f=initial();AhvUsbPhyLease s={0};AhvUsbPhyOps o=ops(&f);
    assert(ahv_usb_phy_acquire(0,&o)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_acquire(&s,0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_verify(0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_verify_hardware(0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_phy_dispose(0)==AHV_USB_ARGUMENT);
    AhvUsbPhyOps bad=o;bad.barrier=0;
    assert(ahv_usb_phy_acquire(&s,&bad)==AHV_USB_ARGUMENT && !f.enters);
    bad=o;bad.clock_ready=0;assert(ahv_usb_phy_acquire(&s,&bad)==AHV_USB_ARGUMENT);
    bad=o;bad.external_cable=0;assert(ahv_usb_phy_acquire(&s,&bad)==AHV_USB_ARGUMENT);
    s.owned=16;assert(ahv_usb_phy_dispose(&s)==AHV_USB_ARGUMENT);
    s.owned=0;s.uncertain=1;assert(ahv_usb_phy_dispose(&s)==AHV_USB_ARGUMENT);
    balanced(&f);
}
int main(void)
{
    ordinary_cycles();inherited_adoption();role_and_admission_conflicts();
    cable_loss_and_clock_loss();startup_faults();cleanup_faults();argument_checks();
    verify_faults_and_adopted_conflict();
    puts("usb PHY0 lease tests passed: admission/adoption/W1C/ownership/faults");
    return 0;
}
