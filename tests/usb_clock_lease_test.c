/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "clock_lease.h"

typedef struct {
    uint32_t words[3];
    unsigned reads,writes,enters,leaves,depth;
    unsigned fail_read,fail_write,drop_write;
    int apply_failed_write;
    uint16_t order[16];
} Fixture;
static const uint16_t offsets[3]={0x60,0xcc,0x2c0};
static unsigned reg(uint16_t offset)
{
    for(unsigned i=0;i<3;++i)if(offset==offsets[i])return i;
    assert(0);return 0;
}
static int read_word(void *context,uint16_t offset,uint32_t *value)
{
    Fixture *f=context;assert(f->depth==1);++f->reads;
    if(f->reads==f->fail_read) {*value=0xdeadbeef;return AHV_USB_IO;}
    *value=f->words[reg(offset)];return 0;
}
static int write_word(void *context,uint16_t offset,uint32_t value)
{
    Fixture *f=context;assert(f->depth==1);unsigned i=reg(offset);
    uint32_t allowed=i==1?0x101u:0x800000u;
    assert(!((value^f->words[i])&~allowed));
    assert(f->writes<16);f->order[f->writes++]=offset;
    int failure=f->writes==f->fail_write;
    if((!failure || f->apply_failed_write) && f->writes!=f->drop_write)
        f->words[i]=value;
    return failure?AHV_USB_IO:0;
}
static uint32_t enter(void *context)
{
    Fixture *f=context;assert(!f->depth);++f->depth;++f->enters;return 0x13579bdf;
}
static void leave(void *context,uint32_t token)
{
    Fixture *f=context;assert(f->depth==1 && token==0x13579bdf);
    --f->depth;++f->leaves;
}
static AhvUsbClockOps ops(Fixture *f)
{return (AhvUsbClockOps){f,read_word,write_word,enter,leave};}
static Fixture initial(void)
{return (Fixture){.words={0x4742u,0x202u,0x4742u}};}
static void restored(Fixture *f,AhvUsbClockLease *s,const uint32_t expected[3])
{
    assert(!memcmp(f->words,expected,sizeof(f->words)));
    assert(!s->owned && !s->uncertain && !s->active && !s->cleanup_error);
    assert(f->enters==f->leaves && !f->depth);
    assert(ahv_usb_clock_verify(s)==AHV_USB_NOT_READY);
}
static void ordinary_cycles(void)
{
    Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
    const uint16_t expected_order[]={0x60,0xcc,0xcc,0x2c0,0x2c0,0xcc,0xcc,0x60};
    for(unsigned cycle=0;cycle<2;++cycle) {
        f.writes=0;assert(!ahv_usb_clock_acquire(&s,&o));
        assert(s.active && s.owned==15 && !s.uncertain);
        assert(!ahv_usb_clock_verify(&s));
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_BUSY);
        /* A later MMC gate, unrelated reset and PHY1 setting must survive. */
        f.words[0]|=0x800u;f.words[2]|=0x1000u;f.words[1]|=0x20000u;
        const uint32_t expected[]={0x4f42u,0x20202u,0x5742u};
        assert(!ahv_usb_clock_dispose(&s));restored(&f,&s,expected);
        assert(f.writes==8 && !memcmp(f.order,expected_order,sizeof(expected_order)));
        assert(!ahv_usb_clock_dispose(&s));
    }
}
static void conflicts(void)
{
    for(unsigned fields=1;fields<16;++fields) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        if(fields&1)f.words[0]|=0x800000u;
        if(fields&2)f.words[1]|=0x100u;
        if(fields&4)f.words[1]|=1u;
        if(fields&8)f.words[2]|=0x800000u;
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_BUSY);
        assert(!f.writes && !s.owned);
        assert(!ahv_usb_clock_dispose(&s));restored(&f,&s,before);
    }
    for(unsigned i=0;i<5;++i) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        unsigned at=i==4?1:i/2*2;
        f.words[at]|=i==4?0x10000u:1u<<(i%2?28:24);
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_BUSY && !f.writes);
        assert(!ahv_usb_clock_dispose(&s));restored(&f,&s,before);
    }
    for(unsigned fault=0;fault<2;++fault) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));unsigned writes=f.writes;
        if(!fault)f.words[0]|=0x1000000u;
        else f.words[2]&=~0x800000u;
        /* Losing a confirmed owned field is a conflict, not cleanup success. */
        assert(ahv_usb_clock_verify(&s)==AHV_USB_BUSY);
        assert(ahv_usb_clock_dispose(&s)==AHV_USB_BUSY && s.owned==15);
        assert(ahv_usb_clock_verify(&s)==AHV_USB_NOT_READY);
        assert(f.writes==writes);
        if(!fault)f.words[0]&=~0x1000000u;
        else f.words[2]|=0x800000u;
        assert(!ahv_usb_clock_dispose(&s));const Fixture original=initial();
        restored(&f,&s,original.words);
    }
}
static void observed_loader_handoffs(void)
{
    /* Full pre-initializer captures: SD leaves DMA on; Tow-Boot does not.
     * OTG/PHY0 is off in both, and the unrelated DMA/MMC bits must survive
     * acquiring, verifying and releasing the real peripheral clock lease. */
    for(unsigned sd=0;sd<2;++sd) {
        const uint32_t before[3]={sd?0x4740u:0x4700u,0,sd?0x4740u:0x4700u};
        Fixture f={0};memcpy(f.words,before,sizeof(before));
        AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));
        assert(!ahv_usb_clock_verify(&s));
        assert((f.words[0]&~0x800000u)==before[0]);
        assert((f.words[2]&~0x800000u)==before[2]);
        assert(!ahv_usb_clock_dispose(&s));restored(&f,&s,before);
    }
}
static void startup_faults(void)
{
    Fixture baseline=initial();AhvUsbClockLease ready={0};AhvUsbClockOps b=ops(&baseline);
    assert(!ahv_usb_clock_acquire(&ready,&b));unsigned reads=baseline.reads;
    assert(!ahv_usb_clock_dispose(&ready));
    for(unsigned fault=1;fault<=reads;++fault) {
        Fixture f=initial();f.fail_read=fault;
        AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_IO && !s.active);
        f.fail_read=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
    for(unsigned fault=1;fault<=4;++fault)for(int applied=0;applied<2;++applied) {
        Fixture f=initial();f.fail_write=fault;f.apply_failed_write=applied;
        AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_IO && s.owned && s.uncertain);
        assert(ahv_usb_clock_verify(&s)==AHV_USB_NOT_READY);
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_BUSY);
        f.fail_write=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
    for(unsigned fault=1;fault<=4;++fault) {
        Fixture f=initial();f.drop_write=fault;
        AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_IO && s.uncertain);
        f.drop_write=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
}
static void cleanup_faults(void)
{
    Fixture baseline=initial();AhvUsbClockLease ready={0};AhvUsbClockOps b=ops(&baseline);
    assert(!ahv_usb_clock_acquire(&ready,&b));unsigned start=baseline.reads;
    assert(!ahv_usb_clock_dispose(&ready));unsigned reads=baseline.reads-start;
    for(unsigned fault=1;fault<=reads;++fault) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));f.fail_read=f.reads+fault;
        assert(ahv_usb_clock_dispose(&s)==AHV_USB_IO && s.owned && !s.active);
        assert(!(s.owned&(s.owned+1u))); /* Retain all prerequisite fields. */
        assert(s.cleanup_error==AHV_USB_IO && !f.depth && f.enters==f.leaves);
        f.fail_read=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
    for(unsigned fault=1;fault<=4;++fault)for(int applied=0;applied<2;++applied) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));f.fail_write=f.writes+fault;
        f.apply_failed_write=applied;
        assert(ahv_usb_clock_dispose(&s)==AHV_USB_IO && s.owned && s.uncertain);
        assert(!(s.owned&(s.owned+1u)));
        assert(!s.active && ahv_usb_clock_verify(&s)==AHV_USB_NOT_READY);
        assert(ahv_usb_clock_acquire(&s,&o)==AHV_USB_BUSY);
        f.fail_write=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
    for(unsigned fault=1;fault<=4;++fault) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));f.drop_write=f.writes+fault;
        assert(ahv_usb_clock_dispose(&s)==AHV_USB_IO && s.owned && s.uncertain);
        assert(!(s.owned&(s.owned+1u)));
        f.drop_write=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
}
static void verification_faults(void)
{
    for(unsigned fault=1;fault<=3;++fault) {
        Fixture f=initial();AhvUsbClockLease s={0};AhvUsbClockOps o=ops(&f);
        assert(!ahv_usb_clock_acquire(&s,&o));f.fail_read=f.reads+fault;
        uint32_t before[3];memcpy(before,f.words,sizeof(before));
        assert(ahv_usb_clock_verify(&s)==AHV_USB_IO && s.last_error==AHV_USB_IO);
        assert(s.active && s.owned==15 && !s.uncertain && f.writes==4);
        assert(!memcmp(before,f.words,sizeof(before)));
        f.fail_read=0;assert(!ahv_usb_clock_dispose(&s));
        const Fixture original=initial();restored(&f,&s,original.words);
    }
}
int main(void)
{
    assert(ahv_usb_clock_acquire(0,0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_clock_verify(0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_clock_dispose(0)==AHV_USB_ARGUMENT);
    AhvUsbClockLease empty={0};assert(!ahv_usb_clock_dispose(&empty));
    AhvUsbClockOps invalid={0};assert(ahv_usb_clock_acquire(&empty,&invalid)==AHV_USB_ARGUMENT);
    empty.owned=16;assert(ahv_usb_clock_dispose(&empty)==AHV_USB_ARGUMENT && empty.owned==16);
    empty.owned=0;empty.uncertain=1;
    assert(ahv_usb_clock_dispose(&empty)==AHV_USB_ARGUMENT && empty.uncertain==1);
    ordinary_cycles();observed_loader_handoffs();conflicts();startup_faults();cleanup_faults();verification_faults();
    puts("MUSB_CLOCK_LEASE_PASS");return 0;
}
