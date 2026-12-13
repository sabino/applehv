/* SPDX-License-Identifier: MIT */
#include "transfers.h"

static int index_of(uint8_t address)
{
    if(address&0x70u || (address&15u)>=AHV_USB_ENDPOINTS) return -1;
    return (address&15u)+((address&0x80u)?AHV_USB_ENDPOINTS:0);
}
static void finish(AhvUsbTransfers *t,AhvUsbEndpoint *e,int status)
{
    int i=e->first;
    if(i<0) return;
    AhvUsbRequest *r=&t->requests[i];
    void *request=r->request;uint32_t actual=r->actual;
    e->first=r->next;if(e->first<0)e->last=-1;
    *r=(AhvUsbRequest){0};
    /* No r/e access after the callback: completion can resubmit or stop. */
    t->memory.complete(t->memory.context,request,status,actual);
}
int ahv_usb_transfers_init(AhvUsbTransfers *t,const AhvUsbMemory *m)
{
    if(!t || !m || !m->length || !m->prepare || !m->read || !m->write || !m->complete)
        return AHV_USB_ARGUMENT;
    *t=(AhvUsbTransfers){.memory=*m};
    for(unsigned i=0;i<AHV_USB_QUEUES;++i)
        t->endpoints[i]=(AhvUsbEndpoint){.first=-1,.last=-1};
    t->endpoints[0].active=t->endpoints[AHV_USB_ENDPOINTS].active=1;
    t->endpoints[0].max_packet=t->endpoints[AHV_USB_ENDPOINTS].max_packet=64;
    return 0;
}
int ahv_usb_endpoint_enable(AhvUsbTransfers *t,uint8_t address,uint8_t type,uint16_t mps)
{
    int i=index_of(address);
    if(!t || i<0 || !mps || mps>AHV_USB_MAX_PACKET || type>3) return AHV_USB_ARGUMENT;
    if(t->stopping)return AHV_USB_NOT_READY;
    unsigned number=address&15u;
    if(!number)return type==0 && mps==64?0:AHV_USB_UNSUPPORTED;
    if(type!=2 && type!=3)return AHV_USB_UNSUPPORTED;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(e->active || e->aborting || e->first>=0)return AHV_USB_BUSY;
    /* Fixed single-buffer halves: EP0 64 bytes, then five IN/OUT pairs.
     * Every FIFO starts in units of eight bytes and the final end is 5184. */
    unsigned half=(number-1u)*2u+((address&0x80u)?0u:1u);
    *e=(AhvUsbEndpoint){.first=-1,.last=-1,.active=1,.type=type,
        .max_packet=mps,.fifo_offset=(uint16_t)(64u+half*512u)};
    return 0;
}
int ahv_usb_submit(AhvUsbTransfers *t,uint8_t address,void *request,uint32_t requested,
                    uint64_t now,uint32_t timeout)
{
    int i=index_of(address),slot=-1;
    if(!t || i<0 || !request)return AHV_USB_ARGUMENT;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(t->stopping || !e->active)return AHV_USB_NOT_READY;
    if(e->stalled)return AHV_USB_BUSY;
    for(unsigned n=0;n<AHV_USB_REQUESTS;++n) {
        if(t->requests[n].used && t->requests[n].request==request)return AHV_USB_BUSY;
        if(!t->requests[n].used && slot<0)slot=(int)n;
    }
    if(slot<0)return AHV_USB_BUSY;
    if(requested>t->memory.length(t->memory.context,request))return AHV_USB_ARGUMENT;
    if(timeout && now>UINT64_MAX-timeout)return AHV_USB_ARGUMENT;
    int rc=t->memory.prepare(t->memory.context,request);if(rc)return rc;
    t->requests[slot]=(AhvUsbRequest){.request=request,.requested=requested,
        .deadline=timeout?now+timeout:0,.next=-1,.used=1};
    if(e->last>=0)t->requests[e->last].next=(int16_t)slot;
    else e->first=(int16_t)slot;
    e->last=(int16_t)slot;return 0;
}
int ahv_usb_next_in(AhvUsbTransfers *t,uint8_t address,void *buffer,uint32_t capacity,
                    uint32_t *bytes)
{
    int i=index_of(address);
    if(!t || i<0 || !(address&0x80u) || !buffer || !bytes)return AHV_USB_ARGUMENT;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(!e->active || e->stalled || e->first<0 || t->stopping)return AHV_USB_NOT_READY;
    AhvUsbRequest *r=&t->requests[e->first];
    if(r->in_flight)return AHV_USB_BUSY;
    uint32_t count=r->requested-r->actual;
    if(count>e->max_packet)count=e->max_packet;
    if(count>capacity)return AHV_USB_ARGUMENT;
    if(count && t->memory.read(t->memory.context,r->request,r->actual,buffer,count)!=count) {
        finish(t,e,AHV_USB_IO);return AHV_USB_IO;
    }
    r->packet=count;r->in_flight=1;*bytes=count;return 0;
}
int ahv_usb_in_acked(AhvUsbTransfers *t,uint8_t address)
{
    int i=index_of(address);
    if(!t || i<0 || !(address&0x80u))return AHV_USB_ARGUMENT;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(e->first<0)return AHV_USB_NOT_READY;
    AhvUsbRequest *r=&t->requests[e->first];
    if(!r->in_flight)return AHV_USB_NOT_READY;
    r->actual+=r->packet;r->zero_sent|=r->packet==0;r->in_flight=0;
    if(r->actual==r->requested && (r->requested || r->zero_sent))finish(t,e,0);
    return 0;
}
int ahv_usb_receive_out(AhvUsbTransfers *t,uint8_t address,const void *buffer,uint32_t count)
{
    int i=index_of(address);
    if(!t || i<0 || (address&0x80u) || (!buffer && count))return AHV_USB_ARGUMENT;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(!e->active || e->stalled || e->first<0 || t->stopping)return AHV_USB_NOT_READY;
    AhvUsbRequest *r=&t->requests[e->first];
    if(count>e->max_packet || count>r->requested-r->actual) {
        finish(t,e,AHV_USB_OVERFLOW);return AHV_USB_OVERFLOW;
    }
    if(count && t->memory.write(t->memory.context,r->request,r->actual,buffer,count)!=count) {
        finish(t,e,AHV_USB_IO);return AHV_USB_IO;
    }
    r->actual+=count;
    if(count<e->max_packet || r->actual==r->requested)finish(t,e,0);
    return 0;
}
int ahv_usb_abort(AhvUsbTransfers *t,uint8_t address,int reason)
{
    int i=index_of(address);
    if(!t || i<0 || !reason)return AHV_USB_ARGUMENT;
    AhvUsbEndpoint *e=&t->endpoints[i];
    if(e->aborting)return AHV_USB_BUSY;
    /* Detach the whole chain before callbacks. A callback may submit a new
     * chain; it is independent of the detached requests being finalized. */
    int first=e->first;e->first=e->last=-1;e->aborting=1;
    while(first>=0) {
        AhvUsbRequest *r=&t->requests[first];int next=r->next;
        void *request=r->request;uint32_t actual=r->actual;*r=(AhvUsbRequest){0};
        t->memory.complete(t->memory.context,request,reason,actual);first=next;
    }
    e->aborting=0;return 0;
}
int ahv_usb_endpoint_disable(AhvUsbTransfers *t,uint8_t address)
{
    int i=index_of(address);
    if(!t || i<0)return AHV_USB_ARGUMENT;
    if(!(address&15u))return AHV_USB_UNSUPPORTED;
    t->endpoints[i].active=0;
    return ahv_usb_abort(t,address,AHV_USB_CANCELLED);
}
int ahv_usb_endpoint_stall(AhvUsbTransfers *t,uint8_t address,int stalled)
{
    int i=index_of(address);
    if(!t || i<0 || (stalled!=0 && stalled!=1))return AHV_USB_ARGUMENT;
    if(!t->endpoints[i].active)return AHV_USB_NOT_READY;
    t->endpoints[i].stalled=(uint8_t)stalled;return 0;
}
void ahv_usb_expire(AhvUsbTransfers *t,uint64_t now)
{
    if(!t)return;
    for(unsigned i=0;i<AHV_USB_QUEUES;++i) {
        AhvUsbEndpoint *e=&t->endpoints[i];unsigned budget=AHV_USB_REQUESTS;
        while(e->first>=0 && budget--) {
            AhvUsbRequest *r=&t->requests[e->first];
            if(!r->deadline || now<r->deadline)break;
            /* Caller flushes any hardware packet before expiring a queue.
             * This engine cannot turn an unacknowledged packet into progress. */
            finish(t,e,AHV_USB_TIMEOUT);
        }
    }
}
void ahv_usb_transfers_stop(AhvUsbTransfers *t,int reason)
{
    if(!t || !reason)return;
    t->stopping=1;
    for(unsigned n=0;n<AHV_USB_QUEUES;++n)
        (void)ahv_usb_abort(t,(uint8_t)(n%AHV_USB_ENDPOINTS|
                            (n>=AHV_USB_ENDPOINTS?0x80u:0)),reason);
}
unsigned ahv_usb_pending(const AhvUsbTransfers *t)
{
    unsigned count=0;
    if(t)for(unsigned i=0;i<AHV_USB_REQUESTS;++i)count+=t->requests[i].used!=0;
    return count;
}
