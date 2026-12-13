/* SPDX-License-Identifier: MIT */
/* Original bounded A64 OTG/PHY0 lease. Numeric fields are documented by the
 * pinned primary CCU source linked in 7e18-musb-peripheral-bringup.md. */
#include "clock_lease.h"

static const uint16_t offsets[3]={0x60,0xcc,0x2c0};
/* Enable bus clock, PHY clock, PHY reset release, then OTG reset release.
 * Cleanup walks the same dependencies backwards. */
static const uint8_t registers[4]={0,1,1,2};
static const uint32_t masks[4]={0x00800000u,0x00000100u,1u,0x00800000u};
static const uint32_t conflicts[3]={0x11000000u,0x00010000u,0x11000000u};

static int valid_ops(const AhvUsbClockOps *o)
{return o && o->read && o->write && o->enter && o->leave;}

static int read_state(AhvUsbClockLease *s,uint32_t live[3])
{
    for(unsigned i=0;i<3;++i) {
        int rc=s->ops.read(s->ops.context,offsets[i],&live[i]);
        if(rc)return rc;
    }
    for(unsigned i=0;i<3;++i)if(live[i]&conflicts[i])return AHV_USB_BUSY;
    for(unsigned i=0;i<4;++i) {
        uint8_t bit=(uint8_t)(1u<<i);
        if(s->uncertain&bit)continue; /* Ambiguous write: either value is ours. */
        uint32_t expected=(s->owned&bit)?masks[i]:(s->saved[registers[i]]&masks[i]);
        if((live[registers[i]]&masks[i])!=expected)return AHV_USB_BUSY;
    }
    return 0;
}
static int write_field(AhvUsbClockLease *s,unsigned step,uint32_t before,uint32_t wanted)
{
    uint8_t bit=(uint8_t)(1u<<step);
    unsigned reg=registers[step];
    uint32_t value=(before&~masks[step])|(wanted&masks[step]),actual=0;
    /* Claim before any potentially ambiguous write, including restore. */
    s->owned|=bit;s->uncertain|=bit;
    int rc=s->ops.write(s->ops.context,offsets[reg],value);
    if(rc)return rc;
    rc=s->ops.read(s->ops.context,offsets[reg],&actual);
    if(rc)return rc;
    if((actual&masks[step])!=(wanted&masks[step]))return AHV_USB_IO;
    s->uncertain&=(uint8_t)~bit;
    return 0;
}

int ahv_usb_clock_acquire(AhvUsbClockLease *s,const AhvUsbClockOps *o)
{
    if(!s || !valid_ops(o))return AHV_USB_ARGUMENT;
    if(s->owned || s->uncertain || s->active)return AHV_USB_BUSY;
    *s=(AhvUsbClockLease){.ops=*o};
    uint32_t token=o->enter(o->context),live[3];
    int rc=0;
    for(unsigned i=0;i<3;++i) {
        rc=o->read(o->context,offsets[i],&s->saved[i]);
        if(rc)goto done;
        if(s->saved[i]&conflicts[i]) {rc=AHV_USB_BUSY;goto done;}
    }
    for(unsigned i=0;i<4;++i)
        if(s->saved[registers[i]]&masks[i]) {rc=AHV_USB_BUSY;goto done;}
    for(unsigned i=0;i<4;++i) {
        rc=read_state(s,live);if(rc)goto done;
        rc=write_field(s,i,live[registers[i]],masks[i]);if(rc)goto done;
    }
    s->active=1;
done:
    s->last_error=rc;o->leave(o->context,token);return rc;
}
int ahv_usb_clock_verify(AhvUsbClockLease *s)
{
    if(!s)return AHV_USB_ARGUMENT;
    if(!s->active || s->owned!=15u || s->uncertain)return AHV_USB_NOT_READY;
    if(!valid_ops(&s->ops))return AHV_USB_ARGUMENT;
    uint32_t token=s->ops.enter(s->ops.context),live[3];
    int rc=read_state(s,live);
    s->last_error=rc;s->ops.leave(s->ops.context,token);return rc;
}
int ahv_usb_clock_dispose(AhvUsbClockLease *s)
{
    if(!s)return AHV_USB_ARGUMENT;
    if((s->owned&0xf0u) || (s->uncertain&(uint8_t)~s->owned))
        return AHV_USB_ARGUMENT;
    if(!s->owned && !s->uncertain) {s->active=0;s->cleanup_error=0;return 0;}
    if(!valid_ops(&s->ops))return AHV_USB_ARGUMENT;
    uint32_t token=s->ops.enter(s->ops.context),live[3];
    int rc=0;s->active=0;
    for(unsigned remaining=4;remaining;--remaining) {
        unsigned i=remaining-1u,reg=registers[i];
        uint8_t bit=(uint8_t)(1u<<i);
        if(!(s->owned&bit))continue;
        rc=read_state(s,live);if(rc)break;
        uint32_t saved=s->saved[reg]&masks[i];
        /* An unapplied failed write already has its original value. */
        if((live[reg]&masks[i])!=saved) {
            rc=write_field(s,i,live[reg],saved);if(rc)break;
        }
        s->owned&=(uint8_t)~bit;s->uncertain&=(uint8_t)~bit;
    }
    s->cleanup_error=rc;s->ops.leave(s->ops.context,token);return rc;
}
