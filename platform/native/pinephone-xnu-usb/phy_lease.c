/* SPDX-License-Identifier: MIT */
/* Original bounded A64 PHY0 peripheral lease. Numeric provenance and explicit
 * hardware limits are recorded in docs/drafts/usb-phy0-lease.md. */
#include "phy_lease.h"

/* Wake PHY0, route it to MUSB, enable device pullups/ID, then admit cable VBUS.
 * Reverse cleanup withdraws our forced VBUS before restoring route/power. */
static const uint8_t registers[4]={AHV_USB_PHY_PMU0,AHV_USB_PHY_ROUTE,
                                 AHV_USB_PHY_ISCR,AHV_USB_PHY_ISCR};
static const uint32_t masks[4]={2u,1u,0x0003c000u,0x00003000u};
static const uint32_t wanted[4]={0u,1u,0x0003c000u,0x00003000u};
/* Read-only ISCR status and sticky change flags must not be reflected into a
 * control write. Zero does not acknowledge the change flags. */
static const uint32_t iscr_noncontrol=0x7f000070u;

static int valid_ops(const AhvUsbPhyOps *o)
{
    return o && o->read && o->write && o->barrier && o->enter && o->leave &&
           o->clock_ready && o->external_cable;
}
static int cable_ready(AhvUsbPhyLease *s)
{
    uint8_t present=0;
    int rc=s->ops.external_cable(s->ops.context,&present);
    if(rc)return rc;
    if(present>1u)return AHV_USB_ARGUMENT;
    return present?AHV_USB_OK:AHV_USB_NOT_READY;
}
static int read_state(AhvUsbPhyLease *s,uint32_t live[3])
{
    int rc=s->ops.clock_ready(s->ops.context);
    if(rc)return rc;
    rc=s->ops.barrier(s->ops.context);if(rc)return rc;
    for(unsigned i=0;i<3;++i) {
        rc=s->ops.read(s->ops.context,(uint8_t)i,&live[i]);if(rc)return rc;
    }
    for(unsigned i=0;i<4;++i) {
        uint8_t bit=(uint8_t)(1u<<i);
        uint32_t actual=live[registers[i]]&masks[i];
        uint32_t original=s->saved[registers[i]]&masks[i];
        if(s->uncertain&bit) {
            /* An ambiguous whole-word write may be applied or unapplied.
             * A third field value cannot safely be attributed to this lease. */
            if(actual!=original && actual!=wanted[i])return AHV_USB_BUSY;
        } else if(actual!=((s->owned&bit)?wanted[i]:original))
            return AHV_USB_BUSY;
    }
    return 0;
}
static int write_field(AhvUsbPhyLease *s,unsigned step,uint32_t before,uint32_t target)
{
    uint8_t bit=(uint8_t)(1u<<step),reg=registers[step];
    uint32_t value=(before&~masks[step])|(target&masks[step]),actual=0;
    int rc=s->ops.clock_ready(s->ops.context);if(rc)return rc;
    if(reg==AHV_USB_PHY_ISCR) {
        value&=~iscr_noncontrol;
        if((value&0x3000u)==0x3000u) {rc=cable_ready(s);if(rc)return rc;}
    }
    /* Claim before a write/barrier/readback can fail ambiguously. */
    s->owned|=bit;s->uncertain|=bit;
    rc=s->ops.write(s->ops.context,reg,value);if(rc)return rc;
    rc=s->ops.barrier(s->ops.context);if(rc)return rc;
    rc=s->ops.read(s->ops.context,reg,&actual);if(rc)return rc;
    if((actual&masks[step])!=(target&masks[step]))return AHV_USB_IO;
    s->uncertain&=(uint8_t)~bit;
    return 0;
}

int ahv_usb_phy_acquire(AhvUsbPhyLease *s,const AhvUsbPhyOps *o)
{
    if(!s || !valid_ops(o))return AHV_USB_ARGUMENT;
    if(s->owned || s->uncertain || s->active)return AHV_USB_BUSY;
    s->ops=*o;s->owned=0;s->uncertain=0;s->active=0;
    s->last_error=0;s->cleanup_error=0;
    uint32_t token=o->enter(o->context),live[3];
    int rc=o->clock_ready(o->context);if(rc)goto done;
    rc=cable_ready(s);if(rc)goto done;
    rc=o->barrier(o->context);if(rc)goto done;
    for(unsigned i=0;i<3;++i) {
        rc=o->read(o->context,(uint8_t)i,&s->saved[i]);if(rc)goto done;
    }
    /* Unforced or device-high fields are admissible. Explicit host/low and
     * reserved force encodings conflict rather than being silently adopted. */
    for(unsigned shift=12;shift<=14;shift+=2) {
        uint32_t role=(s->saved[AHV_USB_PHY_ISCR]>>shift)&3u;
        if(role && role!=3u) {rc=AHV_USB_BUSY;goto done;}
    }
    for(unsigned i=0;i<4;++i) {
        rc=read_state(s,live);if(rc)goto done;
        rc=cable_ready(s);if(rc)goto done;
        if((live[registers[i]]&masks[i])!=wanted[i]) {
            rc=write_field(s,i,live[registers[i]],wanted[i]);if(rc)goto done;
        }
    }
    /* Recheck all fields and external cable before making the lease usable. */
    rc=read_state(s,live);if(rc)goto done;
    rc=cable_ready(s);if(rc)goto done;
    s->active=1;
done:
    s->last_error=rc;o->leave(o->context,token);return rc;
}
static int verify(AhvUsbPhyLease *s,unsigned require_cable)
{
    if(!s)return AHV_USB_ARGUMENT;
    if(!s->active || s->uncertain)return AHV_USB_NOT_READY;
    if(!valid_ops(&s->ops) || (s->owned&0xf0u))return AHV_USB_ARGUMENT;
    uint32_t token=s->ops.enter(s->ops.context),live[3];
    int rc=read_state(s,live);if(!rc && require_cable)rc=cable_ready(s);
    s->last_error=rc;s->ops.leave(s->ops.context,token);return rc;
}
int ahv_usb_phy_verify(AhvUsbPhyLease *s)
{return verify(s,1);}
int ahv_usb_phy_verify_hardware(AhvUsbPhyLease *s)
{return verify(s,0);}
int ahv_usb_phy_dispose(AhvUsbPhyLease *s)
{
    if(!s)return AHV_USB_ARGUMENT;
    if((s->owned&0xf0u) || (s->uncertain&(uint8_t)~s->owned))
        return AHV_USB_ARGUMENT;
    if(!s->owned) {s->active=0;s->cleanup_error=0;return 0;}
    if(!valid_ops(&s->ops))return AHV_USB_ARGUMENT;
    uint32_t token=s->ops.enter(s->ops.context),live[3];
    int rc=0;s->active=0;
    for(unsigned remaining=4;remaining;--remaining) {
        unsigned i=remaining-1u,reg=registers[i];
        uint8_t bit=(uint8_t)(1u<<i);
        if(!(s->owned&bit))continue;
        rc=read_state(s,live);if(rc)break;
        uint32_t target=s->saved[reg]&masks[i];
        if((live[reg]&masks[i])!=target) {
            rc=write_field(s,i,live[reg],target);if(rc)break;
        }
        s->owned&=(uint8_t)~bit;s->uncertain&=(uint8_t)~bit;
    }
    s->cleanup_error=rc;s->ops.leave(s->ops.context,token);return rc;
}
