/* SPDX-License-Identifier: MIT */
/* Original bounded serial initializer. Numeric primary-source comparison and
 * hidden-state limits: docs/drafts/usb-phy0-transport4-diagnosis.md. */
#include "phy_serial.h"

enum { ADDRESS_DATA=0xff80u, COMMAND=0xff81u, STROBES=5u };

static int valid(const AhvUsbPhySerialOps *o)
{
    return o && o->read32 && o->write32 && o->read8 && o->write8 &&
           o->barrier && o->enter && o->leave && o->exclusive_ready;
}
static int ready(AhvUsbPhySerial *s)
{
    ++s->exclusive_checks;
    return s->ops.exclusive_ready(s->ops.context);
}
static int read_word(AhvUsbPhySerial *s,uint32_t *value)
{
    ++s->reads32;
    int rc=s->ops.read32(s->ops.context,value);
    if(!rc){s->latest=*value;s->latest_valid=1;}
    return rc;
}
static int read_byte(AhvUsbPhySerial *s,uint8_t *value)
{
    ++s->reads8;
    return s->ops.read8(s->ops.context,value);
}
static int barrier(AhvUsbPhySerial *s)
{
    ++s->barriers;
    return s->ops.barrier(s->ops.context);
}
/* Claim before a write can fail ambiguously. A successful command readback
 * resolves only the transport fields, never the hidden analog transaction. */
static int write_command(AhvUsbPhySerial *s,uint32_t value,int byte,int pulse)
{
    int rc=ready(s);
    if(rc)return rc;
    s->pending=byte?((s->expected&0xff00u)|(value&0x81u)):(value&COMMAND);
    s->transport_owned=1;s->uncertain=1;
    if(pulse){s->reset_required=1;++s->pulses_attempted;}
    if(byte){++s->writes8;rc=s->ops.write8(s->ops.context,(uint8_t)value);}
    else {++s->writes32;rc=s->ops.write32(s->ops.context,value);}
    if(rc)return rc;
    rc=barrier(s);if(rc)return rc;
    uint32_t live=0;
    rc=read_word(s,&live);if(rc)return rc;
    if((live&COMMAND)!=s->pending || (live&4u))return AHV_USB_BUSY;
    s->expected=s->pending;s->uncertain=0;
    return 0;
}
static int transaction(AhvUsbPhySerial *s,unsigned address,unsigned data,
                       unsigned bits)
{
    /* The pinned A64 references require an explicit whole-port zero at the
     * start of EACH transaction, before changing address/data and pulsing. */
    int rc=write_command(s,0,0,0);if(rc)return rc;
    for(unsigned i=0;i<bits;++i){
        uint32_t live=0;
        rc=read_word(s,&live);if(rc)return rc;
        if((live&COMMAND)!=s->expected || (live&STROBES))return AHV_USB_BUSY;
        rc=write_command(s,(live&~0xff00u)|((address+i)<<8),0,0);
        if(rc)return rc;
        uint8_t low=0;
        rc=read_byte(s,&low);if(rc)return rc;
        if((low&STROBES) || (low&0x81u)!=(s->expected&0x81u))
            return AHV_USB_BUSY;
        low=(uint8_t)((low&~0x81u)|((data&1u)?0x80u:0u));
        rc=write_command(s,low,1,0);if(rc)return rc;
        rc=read_byte(s,&low);if(rc)return rc;
        if((low&STROBES) || (low&0x81u)!=(s->expected&0x81u))
            return AHV_USB_BUSY;
        rc=write_command(s,low|1u,1,1);if(rc)return rc;
        rc=read_byte(s,&low);if(rc)return rc;
        if((low&5u)!=1u || (low&0x81u)!=(s->expected&0x81u))
            return AHV_USB_BUSY;
        rc=write_command(s,low&~1u,1,0);if(rc)return rc;
        ++s->pulses_completed;
        data>>=1;
    }
    ++s->transactions_completed;
    return 0;
}
int ahv_usb_phy_serial_apply(AhvUsbPhySerial *s,const AhvUsbPhySerialOps *o)
{
    if(!s || !valid(o))return AHV_USB_ARGUMENT;
    if(s->started || s->transport_owned || s->uncertain || s->reset_required)
        return AHV_USB_BUSY;
    s->ops=*o;
    uint32_t token=o->enter(o->context),live=0;
    int rc=ready(s);
    if(!rc)rc=read_word(s,&live);
    if(!rc && (live&STROBES))rc=AHV_USB_BUSY;
    if(!rc){
        s->initial=live;s->initial_valid=1;s->expected=live&COMMAND;
        s->started=1;s->active=1;
        rc=transaction(s,0x0c,1,1);
        if(!rc)rc=transaction(s,0x20,0x14,5);
        if(!rc)rc=transaction(s,0x2a,3,2);
        if(!rc)s->issued=1;
    }
    s->error=rc;
    o->leave(o->context,token);
    return rc;
}
int ahv_usb_phy_serial_verify_command(AhvUsbPhySerial *s)
{
    if(!s || !valid(&s->ops))return AHV_USB_ARGUMENT;
    if(!s->active || !s->issued || s->uncertain || !s->reset_required ||
       s->pulses_completed!=8 || s->pulses_attempted!=8 ||
       s->transactions_completed!=3)return AHV_USB_NOT_READY;
    uint32_t token=s->ops.enter(s->ops.context),live=0;
    int rc=ready(s);
    if(!rc)rc=barrier(s);
    if(!rc)rc=read_word(s,&live);
    if(!rc && ((live&COMMAND)!=s->expected || (live&STROBES)))rc=AHV_USB_BUSY;
    s->error=rc;
    s->ops.leave(s->ops.context,token);
    return rc;
}
int ahv_usb_phy_serial_restore_command(AhvUsbPhySerial *s)
{
    if(!s || !valid(&s->ops))return AHV_USB_ARGUMENT;
    if(!s->transport_owned)return 0;
    uint32_t token=s->ops.enter(s->ops.context),live=0;
    int rc=ready(s);
    if(!rc)rc=barrier(s);
    if(!rc)rc=read_word(s,&live);
    if(!rc && ((live&STROBES) ||
       ((live&COMMAND)!=s->expected &&
        (!s->uncertain || (live&COMMAND)!=s->pending))))rc=AHV_USB_BUSY;
    if(!rc){
        /* Preserve unknown live bits. Both PHY strobe bits stay zero, so this
         * transport-only restoration cannot issue an inverse analog pulse. */
        s->expected=live&COMMAND;
        rc=write_command(s,(live&~ADDRESS_DATA)|(s->initial&ADDRESS_DATA),0,0);
        if(!rc){s->transport_owned=0;s->uncertain=0;s->active=0;}
    }
    s->cleanup_error=rc;
    s->ops.leave(s->ops.context,token);
    return rc;
}
