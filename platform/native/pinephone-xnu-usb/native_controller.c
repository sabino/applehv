/* SPDX-License-Identifier: MIT */
#include "native_controller.h"
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
/* Explicit native parent policy. Its owner verifies actual PIO readback and
 * performs any genuine stock-client recycle under this same family gate. */
extern int ahv_usb_native_lockdown_connect_reconcile(AhvUsbController *,int);
#endif
static const uint8_t assigned[AHV_USB_FUNCTION_PIPES]={0x01,0x81,0x82,0x02,0x83};
static int valid_endpoint(uint8_t ep)
{return !(ep&0x70u) && (ep&15u)<AHV_USB_ENDPOINTS;}
static int fail(AhvUsbController *c,int rc)
{
    c->error=rc;c->planned=0;c->configuration=0;
    c->descriptors_ready=0;c->connect_requested=0;
    /* Keep the allocation alive on failed hardware disconnect/flush. */
    int off=c->transport.connect(c->transport.context,0);
    if(!off)c->connected=0;
    return rc;
}
int ahv_usb_controller_init(AhvUsbController *c,const AhvUsbMemory *m,
                            const AhvUsbTransport *h)
{
    if(!c || !h || !h->ready || !h->cable || !h->speed || !h->connect ||
       !h->stage_address || !h->apply_address || !h->enable || !h->disable ||
       !h->stall || !h->halted || !h->reset_toggle || !h->flush)
        return AHV_USB_ARGUMENT;
    *c=(AhvUsbController){.transport=*h};
    return ahv_usb_transfers_init(&c->transfers,m);
}
int ahv_usb_controller_plan(AhvUsbController *c,const AhvUsbPipePlan *p,unsigned n,
                            uint8_t *ids,unsigned capacity)
{
    if(!c || !p || !ids)return AHV_USB_ARGUMENT;
    if(c->stopped)return AHV_USB_NOT_READY;
    if(n!=AHV_USB_FUNCTION_PIPES || capacity!=n)return fail(c,AHV_USB_UNSUPPORTED);
    for(unsigned i=0;i<n;++i) {
        uint8_t direction=(assigned[i]&0x80u)!=0;
        uint8_t type=i==2?3:2,interval=i==2?64:0;
        if(p[i].direction!=direction || p[i].type!=type || p[i].max_packet!=64 ||
           p[i].interval!=interval)return fail(c,AHV_USB_UNSUPPORTED);
    }
    for(unsigned i=0;i<n;++i)c->endpoint_ids[i]=ids[i]=assigned[i];
    c->planned=1;return 0;
}
int ahv_usb_controller_reconcile(AhvUsbController *c)
{
    if(!c)return AHV_USB_ARGUMENT;
    int on=!c->stopped && c->connect_requested && c->planned && c->descriptors_ready &&
        c->transport.ready(c->transport.context) && c->transport.cable(c->transport.context) &&
        c->transport.speed(c->transport.context)!=2;
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
    return ahv_usb_native_lockdown_connect_reconcile(c,on);
#else
    if(on==c->connected)return on?0:AHV_USB_NOT_READY;
    int rc=c->transport.connect(c->transport.context,on);
    if(rc) {c->error=rc;return rc;}
    c->connected=(uint8_t)on;return on?0:AHV_USB_NOT_READY;
#endif
}
int ahv_usb_controller_descriptors(AhvUsbController *c,int valid)
{
    if(!c || (valid!=0 && valid!=1))return AHV_USB_ARGUMENT;
    if(!valid)return fail(c,AHV_USB_UNSUPPORTED);
    if(!c->planned || c->stopped)return AHV_USB_NOT_READY;
    c->descriptors_ready=1;return ahv_usb_controller_reconcile(c);
}
int ahv_usb_controller_connect(AhvUsbController *c,int on)
{
    if(!c || (on!=0 && on!=1))return AHV_USB_ARGUMENT;
    c->connect_requested=(uint8_t)on;
    return ahv_usb_controller_reconcile(c);
}
int ahv_usb_controller_configuration(AhvUsbController *c,int valid)
{
    if(!c || (valid!=0 && valid!=1))return AHV_USB_ARGUMENT;
    if(!valid || !c->planned || !c->descriptors_ready || c->stopped)
        return fail(c,AHV_USB_UNSUPPORTED);
    c->configuration=1;return 0;
}
static int pipe_index(uint8_t address)
{
    for(unsigned i=0;i<AHV_USB_FUNCTION_PIPES;++i)if(assigned[i]==address)return (int)i;
    return -1;
}
int ahv_usb_controller_activate(AhvUsbController *c,uint8_t ep,uint8_t type,
                                uint16_t mps,uint8_t interval)
{
    if(!c)return AHV_USB_ARGUMENT;
    int i=pipe_index(ep);
    if(!c->configuration || i<0 || type!=(i==2?3:2) || mps!=64 || interval!=(i==2?64:0))
        return fail(c,AHV_USB_UNSUPPORTED);
    int rc=ahv_usb_endpoint_enable(&c->transfers,ep,type,mps);
    if(rc)return fail(c,rc);
    unsigned slot=(ep&15u)+((ep&0x80u)?AHV_USB_ENDPOINTS:0);
    rc=c->transport.enable(c->transport.context,ep,type,mps,interval,
                            c->transfers.endpoints[slot].fifo_offset);
    if(rc) {
        c->transfers.endpoints[slot].active=0;
        return fail(c,rc);
    }
    return 0;
}
int ahv_usb_controller_abort(AhvUsbController *c,uint8_t ep,int reason)
{
    if(!c || !valid_endpoint(ep) || !reason)return AHV_USB_ARGUMENT;
    int rc=c->transport.flush(c->transport.context,ep);
    if(rc)return fail(c,rc);
    return ahv_usb_abort(&c->transfers,ep,reason);
}
int ahv_usb_controller_deactivate(AhvUsbController *c,uint8_t ep)
{
    if(!c || pipe_index(ep)<0)return AHV_USB_ARGUMENT;
    int rc=c->transport.disable(c->transport.context,ep);
    if(rc)return fail(c,rc);
    return ahv_usb_endpoint_disable(&c->transfers,ep);
}
int ahv_usb_controller_submit(AhvUsbController *c,uint8_t ep,void *r,uint32_t n,
                                uint64_t now,uint32_t timeout)
{
    if(!c || !valid_endpoint(ep))return AHV_USB_ARGUMENT;
    if(c->stopped || !c->connected || !c->descriptors_ready ||
       ((ep&15u) && !c->configuration))return AHV_USB_NOT_READY;
    /* Queue only. Completion from this frame would free a stock request that
     * the family gated submit still reads after our hook returns. */
    return ahv_usb_submit(&c->transfers,ep,r,n,now,timeout);
}
int ahv_usb_controller_stall(AhvUsbController *c,uint8_t ep,int on)
{
    if(!c || !valid_endpoint(ep) || (on!=0 && on!=1))return AHV_USB_ARGUMENT;
    int rc=c->transport.stall(c->transport.context,ep,on);
    if(rc)return fail(c,rc);
    return ahv_usb_endpoint_stall(&c->transfers,ep,on);
}
int ahv_usb_controller_halted(AhvUsbController *c,uint8_t ep)
{return c && valid_endpoint(ep)?c->transport.halted(c->transport.context,ep):AHV_USB_ARGUMENT;}
int ahv_usb_controller_toggle(AhvUsbController *c,uint8_t ep)
{
    if(!c || !valid_endpoint(ep))return AHV_USB_ARGUMENT;
    int rc=c->transport.reset_toggle(c->transport.context,ep);
    return rc?fail(c,rc):0;
}
int ahv_usb_controller_stage_address(AhvUsbController *c,uint8_t address)
{
    if(!c || address>127)return AHV_USB_ARGUMENT;
    int rc=c->transport.stage_address(c->transport.context,address);
    if(!rc)c->staged_address=address;
    return rc;
}
int ahv_usb_controller_apply_address(AhvUsbController *c,uint8_t address)
{
    if(!c || address>127 || address!=c->staged_address)return AHV_USB_ARGUMENT;
    return c->transport.apply_address(c->transport.context,address);
}
int ahv_usb_controller_setup_allowed(const void *data,uint32_t n)
{
    if(!data || n!=8)return 0;
    const uint8_t *b=data;
    if((b[0]&0x60u)==0 && b[1]==6 && (b[3]==6 || b[3]==7))return 0;
    if((b[0]&0x7fu)==0 && b[1]==3 && b[2]==2 && !b[3])return 0;
    return 1;
}
int ahv_usb_controller_stop(AhvUsbController *c,int reason)
{
    if(!c || !reason)return AHV_USB_ARGUMENT;
    c->stopped=1;c->connect_requested=0;
    int rc=c->transport.connect(c->transport.context,0);
    if(rc) {c->error=rc;return rc;}
    c->connected=0;
    for(unsigned n=0;n<AHV_USB_QUEUES;++n) {
        uint8_t ep=(uint8_t)((n%AHV_USB_ENDPOINTS)|(n>=AHV_USB_ENDPOINTS?0x80u:0));
        rc=c->transport.flush(c->transport.context,ep);
        if(rc) {c->error=rc;return rc;}
    }
    ahv_usb_transfers_stop(&c->transfers,reason);return 0;
}
