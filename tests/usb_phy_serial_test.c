/* SPDX-License-Identifier: MIT */
#include "phy_serial.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t command,calls,fail_at,writes,reads,highs,lows;
    uint32_t guard_calls,fail_guard,flags,entered,left,token;
    uint8_t hidden[256],addresses[8],data[8];
    unsigned depth,apply_failed_write,phase,deny_pulse,drop_write;
    char last;
} Fixture;
enum { ALL_READY=0x7fu };
static int event(Fixture *f,char type)
{
    assert(f->depth==1);
    f->last=type;
    return ++f->calls==f->fail_at?AHV_USB_IO:0;
}
static int r32(void *c,uint32_t *v)
{
    Fixture *f=c;int rc=event(f,'r');++f->reads;
    if(!rc)*v=f->command;
    return rc;
}
static int r8(void *c,uint8_t *v)
{
    Fixture *f=c;int rc=event(f,'r');++f->reads;
    if(!rc)*v=(uint8_t)f->command;
    return rc;
}
static void physical(Fixture *f,uint32_t value,int byte)
{
    assert(!(value&4u));
    uint32_t before=f->command;
    /* Unknown bit1 is a read-only observation. Address/data/PHY0 strobe are
     * writable; this fixture never invents a hidden-state readback mechanism. */
    f->command=byte?((before&~0x81u)|(value&0x81u)):
                            ((before&~0xff81u)|(value&0xff81u));
    if(!(before&1u) && (f->command&1u)){
        unsigned address=(f->command>>8)&255u;
        assert(f->highs<8);
        f->addresses[f->highs]=(uint8_t)address;
        f->data[f->highs]=(uint8_t)((f->command>>7)&1u);
        f->hidden[address]=f->data[f->highs];++f->highs;f->phase=2;
    }else if((before&1u) && !(f->command&1u)){++f->lows;f->phase=0;}
    else if(byte)f->phase=1;
}
static int write(Fixture *f,uint32_t value,int byte)
{
    assert(f->last=='e'); /* No IO between exact admission and the write. */
    int rc=event(f,'w');++f->writes;
    if((!rc || f->apply_failed_write) && f->writes!=f->drop_write)
        physical(f,value,byte);
    return rc;
}
static int w32(void *c,uint32_t v){return write(c,v,0);}
static int w8(void *c,uint8_t v){return write(c,v,1);}
static int fence(void *c){return event(c,'b');}
static uint32_t enter(void *c)
{
    Fixture *f=c;assert(!f->depth);f->depth=1;++f->entered;
    return f->token;
}
static void leave(void *c,uint32_t t)
{
    Fixture *f=c;assert(f->depth==1 && t==f->token);
    f->depth=0;++f->left;
}
static int exclusive(void *c)
{
    Fixture *f=c;int rc=event(f,'e');++f->guard_calls;
    if(rc)return rc;
    if(f->flags!=ALL_READY || f->guard_calls==f->fail_guard ||
       (f->deny_pulse && f->phase==1 && f->highs+1==f->deny_pulse))
        return AHV_USB_NOT_READY;
    return 0;
}
static AhvUsbPhySerialOps ops(Fixture *f)
{
    AhvUsbPhySerialOps o={f,r32,w32,r8,w8,fence,enter,leave,exclusive};return o;
}
static void init(Fixture *f)
{
    memset(f,0,sizeof(*f));f->command=0x7782;f->flags=ALL_READY;
    f->token=0x13579u;
    for(unsigned i=0;i<256;++i)f->hidden[i]=0xa5;
}
static void finished(Fixture *f)
{
    assert(!f->depth && f->entered==f->left);
}
static void unchanged_hidden(Fixture *f)
{
    for(unsigned i=0;i<256;++i)assert(f->hidden[i]==0xa5);
}
int main(void)
{
    Fixture base;init(&base);AhvUsbPhySerial s={0};AhvUsbPhySerialOps o=ops(&base);
    assert(ahv_usb_phy_serial_apply(&s,&o)==0);
    uint32_t apply_calls=base.calls,apply_guards=base.guard_calls;
    assert(s.issued && s.reset_required && s.transport_owned && !s.uncertain);
    assert(s.pulses_attempted==8 && s.pulses_completed==8);
    assert(s.transactions_completed==3 && base.writes==35);
    assert(s.writes32==11 && s.writes8==24 && s.barriers==35);
    const uint8_t addresses[8]={0x0c,0x20,0x21,0x22,0x23,0x24,0x2a,0x2b};
    const uint8_t data[8]={1,0,0,1,0,1,1,1};
    assert(memcmp(base.addresses,addresses,8)==0 && memcmp(base.data,data,8)==0);
    for(unsigned i=0;i<256;++i){
        unsigned matched=0;
        for(unsigned j=0;j<8;++j)if(i==addresses[j]){assert(base.hidden[i]==data[j]);matched=1;}
        if(!matched)assert(base.hidden[i]==0xa5);
    }
    assert(ahv_usb_phy_serial_verify_command(&s)==0);
    uint8_t hidden[256];memcpy(hidden,base.hidden,256);
    unsigned cleanup_start=base.calls;
    assert(ahv_usb_phy_serial_restore_command(&s)==0);
    unsigned cleanup_calls=base.calls-cleanup_start;
    assert(base.command==0x7782 && memcmp(hidden,base.hidden,256)==0);
    assert(s.reset_required && !s.transport_owned && !s.active);
    assert(base.highs==8 && base.lows==8);
    assert(ahv_usb_phy_serial_apply(&s,&o)==AHV_USB_BUSY);
    finished(&base);

    /* Every independently required parent condition rejects before any MMIO. */
    for(unsigned i=0;i<7;++i){
        Fixture f;init(&f);f.flags&=~(1u<<i);AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==AHV_USB_NOT_READY);
        assert(!f.reads && !f.writes && !t.reset_required);unchanged_hidden(&f);finished(&f);
    }
    for(unsigned strobe=1;strobe<=4;strobe*=4){
        Fixture f;init(&f);f.command|=strobe;AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==AHV_USB_BUSY);
        assert(!f.writes && !t.reset_required);unchanged_hidden(&f);finished(&f);
    }
    /* Revocation at EACH admission point cannot be bypassed. */
    for(unsigned i=1;i<=apply_guards;++i){
        Fixture f;init(&f);f.fail_guard=i;AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==AHV_USB_NOT_READY);
        assert(f.highs<=8 && t.pulses_completed<=t.pulses_attempted);
        if(f.highs)assert(t.reset_required);
        finished(&f);
    }
    /* A successful MMIO return with a missing write is not accepted on faith. */
    for(unsigned i=1;i<=35;++i){
        Fixture f;init(&f);f.drop_write=i;AhvUsbPhySerial t={0};o=ops(&f);
        int rc=ahv_usb_phy_serial_apply(&t,&o);
        if(!rc){
            /* Dropped idempotent zeros/data preparation can be indistinguishable
             * in command readback, but the semantic pulse vector must match. */
            assert(memcmp(f.addresses,addresses,8)==0 && memcmp(f.data,data,8)==0);
        }else assert(rc==AHV_USB_BUSY && t.uncertain);
        if(f.highs)assert(t.reset_required);
        finished(&f);
    }
    /* Cleanup failure never releases uncertain transport or the reset claim. */
    for(unsigned applied=0;applied<=1;++applied)
    for(unsigned i=1;i<=cleanup_calls;++i){
        Fixture f;init(&f);AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==0);
        f.fail_at=f.calls+i;f.apply_failed_write=applied;
        assert(ahv_usb_phy_serial_restore_command(&t)==AHV_USB_IO);
        assert(t.transport_owned && t.reset_required && t.active);
        f.fail_at=0;
        assert(ahv_usb_phy_serial_restore_command(&t)==0);
        assert(!t.transport_owned && t.reset_required && f.highs==8 && f.lows==8);
        finished(&f);
    }
    for(unsigned i=1;i<=8;++i){
        Fixture f;init(&f);f.deny_pulse=i;AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==AHV_USB_NOT_READY);
        assert(f.highs==i-1 && t.pulses_attempted==i-1);
        assert(t.reset_required==(i>1));finished(&f);
    }
    /* Exhaustive callback faults, including writes which applied then failed. */
    for(unsigned applied=0;applied<=1;++applied)
    for(unsigned i=1;i<=apply_calls;++i){
        Fixture f;init(&f);f.fail_at=i;f.apply_failed_write=applied;
        AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)!=0);
        assert(!t.issued && t.pulses_completed<=t.pulses_attempted);
        if(f.highs)assert(t.reset_required);
        unsigned reset_claim=t.reset_required,pulses=f.highs;
        f.fail_at=0;
        int rc=ahv_usb_phy_serial_restore_command(&t);
        if(f.command&1u)assert(rc==AHV_USB_BUSY && t.transport_owned);
        else assert(rc==0);
        assert(t.reset_required==reset_claim && f.highs==pulses);
        finished(&f);
    }
    /* A foreign address or PHY1 strobe must not be overwritten during cleanup. */
    for(unsigned i=0;i<2;++i){
        Fixture f;init(&f);AhvUsbPhySerial t={0};o=ops(&f);
        assert(ahv_usb_phy_serial_apply(&t,&o)==0);
        f.command^=i?4u:0x100u;unsigned writes=f.writes;
        assert(ahv_usb_phy_serial_verify_command(&t)==AHV_USB_BUSY);
        assert(ahv_usb_phy_serial_restore_command(&t)==AHV_USB_BUSY);
        assert(f.writes==writes && t.transport_owned && t.reset_required);finished(&f);
    }
    Fixture f;init(&f);AhvUsbPhySerial t={0};o=ops(&f);o.read8=0;
    assert(ahv_usb_phy_serial_apply(&t,&o)==AHV_USB_ARGUMENT);
    assert(!f.entered && !f.calls);
    puts("SYNTHETIC_USB_PHY_SERIAL_PASS");
    return 0;
}
