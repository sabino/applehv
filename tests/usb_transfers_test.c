/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "transfers.h"
typedef struct { uint8_t data[1200];uint32_t length,actual;int prepares,ends,status; } Request;
typedef struct { AhvUsbTransfers *transfers;int prepare_fail,copy_short;
    Request *resubmit;int resubmit_rc;uint8_t resubmit_ep; } Memory;
static uint32_t length(void *v,void *p) { (void)v;return ((Request *)p)->length; }
static int prepare(void *v,void *p)
{ Memory *m=v;if(m->prepare_fail)return AHV_USB_IO;((Request *)p)->prepares++;return 0; }
static uint32_t read_bytes(void *v,void *p,uint32_t at,void *out,uint32_t n)
{
    Request *r=p;assert(at<=r->length && n<=r->length-at);
    if(((Memory *)v)->copy_short && n)n--;
    memcpy(out,r->data+at,n);return n;
}
static uint32_t write_bytes(void *v,void *p,uint32_t at,const void *in,uint32_t n)
{
    Request *r=p;assert(at<=r->length && n<=r->length-at);
    if(((Memory *)v)->copy_short && n)n--;
    memcpy(r->data+at,in,n);return n;
}
static void complete(void *v,void *p,int status,uint32_t actual)
{
    Memory *m=v;Request *r=p;assert(r->prepares>r->ends);r->ends++;r->status=status;r->actual=actual;
    if(m->resubmit) {
        Request *next=m->resubmit;m->resubmit=0;
        m->resubmit_rc=ahv_usb_submit(m->transfers,m->resubmit_ep,next,next->length,100,10);
    }
}
static void setup(AhvUsbTransfers *t,Memory *m)
{
    *m=(Memory){.transfers=t};AhvUsbMemory cb={m,length,prepare,read_bytes,write_bytes,complete};
    assert(!ahv_usb_transfers_init(t,&cb));
    assert(!ahv_usb_endpoint_enable(t,0x81,2,512));
    assert(!ahv_usb_endpoint_enable(t,1,2,512));
}
int main(void)
{
    AhvUsbTransfers t;Memory m;uint8_t packet[512];uint32_t n;
    setup(&t,&m);Request in={.length=1024};
    for(unsigned i=0;i<in.length;i++)in.data[i]=(uint8_t)(i*31u);
    assert(!ahv_usb_submit(&t,0x81,&in,1024,0,100));assert(!in.ends);
    assert(!ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n) && n==512);
    assert(!memcmp(packet,in.data,512) && !in.actual && !in.ends);
    assert(ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n)==AHV_USB_BUSY);
    assert(!ahv_usb_in_acked(&t,0x81) && !in.ends);
    assert(!ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n) && n==512);
    assert(!memcmp(packet,in.data+512,512));assert(!ahv_usb_in_acked(&t,0x81));
    assert(in.ends==1 && in.actual==1024 && !in.status && !ahv_usb_pending(&t));
    assert(ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n)==AHV_USB_NOT_READY);
    assert(ahv_usb_in_acked(&t,0x81)==AHV_USB_NOT_READY);
    /* Explicit ZLP owns a separate request and completes only after ack. */
    Request zlp={0};assert(!ahv_usb_submit(&t,0x80,&zlp,0,0,0));
    assert(!ahv_usb_next_in(&t,0x80,packet,sizeof(packet),&n) && !n && !zlp.ends);
    assert(!ahv_usb_in_acked(&t,0x80));assert(zlp.ends==1 && !zlp.actual && !zlp.status);
    /* Short OUT and zero OUT are actual bus packets, not queue success. */
    Request out={.length=1024};memset(packet,0x5a,sizeof(packet));
    assert(!ahv_usb_submit(&t,1,&out,1024,0,0));
    assert(!ahv_usb_receive_out(&t,1,packet,512) && !out.ends);
    assert(!ahv_usb_receive_out(&t,1,packet,7));
    assert(out.ends==1 && out.actual==519 && !out.status && out.data[518]==0x5a);
    Request short_zero={.length=50};assert(!ahv_usb_submit(&t,1,&short_zero,50,0,0));
    assert(!ahv_usb_receive_out(&t,1,0,0));assert(short_zero.ends==1 && !short_zero.actual);
    Request overflow={.length=10};assert(!ahv_usb_submit(&t,1,&overflow,10,0,0));
    assert(ahv_usb_receive_out(&t,1,packet,11)==AHV_USB_OVERFLOW);
    assert(overflow.ends==1 && overflow.status==AHV_USB_OVERFLOW && !overflow.actual);
    /* Reject before prepare; failed preparation has no callback ownership. */
    Request invalid={.length=4};
    assert(ahv_usb_submit(&t,0x86,&invalid,4,0,0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_submit(&t,0x81,&invalid,5,0,0)==AHV_USB_ARGUMENT);
    assert(ahv_usb_submit(&t,0x81,&invalid,4,UINT64_MAX,1)==AHV_USB_ARGUMENT);
    m.prepare_fail=1;assert(ahv_usb_submit(&t,0x81,&invalid,4,0,0)==AHV_USB_IO);
    assert(!invalid.prepares && !invalid.ends);m.prepare_fail=0;
    /* Partial descriptor copy never becomes packet progress. */
    m.copy_short=1;Request bad_in={.length=8};assert(!ahv_usb_submit(&t,0x81,&bad_in,8,0,0));
    assert(ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n)==AHV_USB_IO);
    assert(bad_in.status==AHV_USB_IO && !bad_in.actual && bad_in.ends==1);
    Request bad_out={.length=8};assert(!ahv_usb_submit(&t,1,&bad_out,8,0,0));
    assert(ahv_usb_receive_out(&t,1,packet,8)==AHV_USB_IO);
    assert(bad_out.status==AHV_USB_IO && !bad_out.actual && bad_out.ends==1);m.copy_short=0;
    /* Abort retains acknowledged bytes; callback submission is a new queue. */
    Request a={.length=1024},b={.length=32},c={.length=13};
    assert(!ahv_usb_submit(&t,0x81,&a,1024,0,0));assert(!ahv_usb_submit(&t,0x81,&b,32,0,0));
    assert(!ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n));assert(!ahv_usb_in_acked(&t,0x81));
    assert(!ahv_usb_next_in(&t,0x81,packet,sizeof(packet),&n));
    m.resubmit=&c;m.resubmit_ep=0x81;assert(!ahv_usb_abort(&t,0x81,AHV_USB_CANCELLED));
    assert(a.ends==1 && a.actual==512 && a.status==AHV_USB_CANCELLED);
    assert(b.ends==1 && !b.actual && b.status==AHV_USB_CANCELLED);
    assert(!m.resubmit_rc && ahv_usb_pending(&t)==1 && !c.ends);
    ahv_usb_expire(&t,109);assert(!c.ends);ahv_usb_expire(&t,110);
    assert(c.ends==1 && c.status==AHV_USB_TIMEOUT && !c.actual);
    /* Pool exhaustion is a real failure and duplicate requests reject. */
    Request pool[AHV_USB_REQUESTS+1]={0};
    for(unsigned i=0;i<AHV_USB_REQUESTS;++i)assert(!ahv_usb_submit(&t,0x81,&pool[i],0,0,0));
    assert(ahv_usb_submit(&t,0x81,&pool[0],0,0,0)==AHV_USB_BUSY);
    assert(ahv_usb_submit(&t,0x81,&pool[AHV_USB_REQUESTS],0,0,0)==AHV_USB_BUSY);
    m.resubmit=&pool[AHV_USB_REQUESTS];m.resubmit_ep=0x81;
    ahv_usb_transfers_stop(&t,AHV_USB_CANCELLED);
    assert(m.resubmit_rc==AHV_USB_NOT_READY && !ahv_usb_pending(&t));
    for(unsigned i=0;i<AHV_USB_REQUESTS;++i)assert(pool[i].ends==1);
    ahv_usb_transfers_stop(&t,AHV_USB_CANCELLED);
    for(unsigned i=0;i<AHV_USB_REQUESTS;++i)assert(pool[i].ends==1);
    /* All ten physical FIFO halves are finite, distinct and disjoint. */
    setup(&t,&m);
    assert(ahv_usb_endpoint_enable(&t,0x82,1,512)==AHV_USB_UNSUPPORTED);
    assert(ahv_usb_endpoint_enable(&t,0x82,2,513)==AHV_USB_ARGUMENT);
    for(unsigned ep=1;ep<6;++ep)for(unsigned direction=0;direction<2;++direction) {
        uint8_t address=(uint8_t)(ep|(direction?0x80u:0));
        if(ep>1)assert(!ahv_usb_endpoint_enable(&t,address,2,512));
        AhvUsbEndpoint *e=&t.endpoints[ep+(direction?6:0)];
        assert(!(e->fifo_offset&7) && e->fifo_offset>=64 && e->fifo_offset+512<=8192);
        for(unsigned previous=1;previous<12;++previous) {
            AhvUsbEndpoint *p=&t.endpoints[previous];
            if(p==e || !p->active || previous==6)continue;
            assert(e->fifo_offset+512<=p->fifo_offset || p->fifo_offset+512<=e->fifo_offset);
        }
    }
    assert(!ahv_usb_endpoint_stall(&t,0x81,1));
    assert(ahv_usb_submit(&t,0x81,&invalid,4,0,0)==AHV_USB_BUSY);
    assert(!ahv_usb_endpoint_stall(&t,0x81,0));
    assert(!ahv_usb_endpoint_disable(&t,0x81));
    assert(ahv_usb_submit(&t,0x81,&invalid,4,0,0)==AHV_USB_NOT_READY);
    assert(!ahv_usb_endpoint_enable(&t,0x81,2,512));
    puts("SYNTHETIC_USB_TRANSFERS_PASS");return 0;
}
