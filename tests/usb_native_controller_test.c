/* SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "native_controller.h"
typedef struct {unsigned count,prepared,completed,actual;int status;uint8_t bytes[128];} Request;
typedef struct {
    int ready,cable,speed,connected,fail_enable,fail_flush;
    unsigned enables,flushes,completions;uint8_t staged,applied,halt[256];
    AhvUsbController *controller;Request *resubmit;
} Fixture;
static uint32_t length(void *context,void *request)
{(void)context;return ((Request *)request)->count;}
static int prepare(void *context,void *request)
{(void)context;Request *r=request;++r->prepared;return 0;}
static uint32_t read_bytes(void *context,void *request,uint32_t off,void *p,uint32_t n)
{(void)context;memcpy(p,((Request *)request)->bytes+off,n);return n;}
static uint32_t write_bytes(void *context,void *request,uint32_t off,const void *p,uint32_t n)
{(void)context;memcpy(((Request *)request)->bytes+off,p,n);return n;}
static void complete(void *context,void *request,int status,uint32_t actual)
{
    Fixture *f=context;Request *r=request;
    assert(r->prepared==1 && !r->completed);++r->completed;++f->completions;
    r->status=status;r->actual=actual;
    if(f->resubmit) {
        Request *next=f->resubmit;f->resubmit=0;
        assert(ahv_usb_controller_submit(f->controller,0x83,next,next->count,0,0)==AHV_USB_NOT_READY);
    }
}
static int ready(void *p){return ((Fixture *)p)->ready;}
static int cable(void *p){return ((Fixture *)p)->cable;}
static int speed(void *p){return ((Fixture *)p)->speed;}
static int connect(void *p,int on){((Fixture *)p)->connected=on;return 0;}
static int stage(void *p,uint8_t a){((Fixture *)p)->staged=a;return 0;}
static int apply(void *p,uint8_t a){((Fixture *)p)->applied=a;return 0;}
static int enable(void *p,uint8_t ep,uint8_t type,uint16_t mps,uint8_t interval,uint16_t fifo)
{
    Fixture *f=p;assert(ep && (type==2 || type==3) && mps==64);
    assert(interval==(ep==0x82?64:0) && fifo>=64 && fifo+512<=AHV_USB_FIFO_BYTES);
    ++f->enables;return f->fail_enable?AHV_USB_IO:0;
}
static int disable(void *p,uint8_t ep){(void)p;assert(ep);return 0;}
static int stall(void *p,uint8_t ep,int on){((Fixture *)p)->halt[ep]=(uint8_t)on;return 0;}
static int halted(void *p,uint8_t ep){return ((Fixture *)p)->halt[ep];}
static int toggle(void *p,uint8_t ep){(void)p;(void)ep;return 0;}
static int flush(void *p,uint8_t ep)
{Fixture *f=p;(void)ep;++f->flushes;return f->fail_flush?AHV_USB_IO:0;}
static void initialize(AhvUsbController *c,Fixture *f)
{
    *f=(Fixture){.ready=1,.cable=1,.speed=1,.controller=c};
    AhvUsbMemory memory={f,length,prepare,read_bytes,write_bytes,complete};
    AhvUsbTransport transport={f,ready,cable,speed,connect,stage,apply,enable,disable,
        stall,halted,toggle,flush};
    assert(!ahv_usb_controller_init(c,&memory,&transport));
}
static void admission(AhvUsbController *c,Fixture *f)
{
    AhvUsbPipePlan plan[5]={{0,2,0,64},{1,2,0,64},{1,3,64,64},{0,2,0,64},{1,2,0,64}};
    uint8_t ids[5]={0};
    assert(ahv_usb_controller_connect(c,1)==AHV_USB_NOT_READY && !f->connected);
    assert(!ahv_usb_controller_plan(c,plan,5,ids,5));
    assert(!memcmp(ids,(uint8_t[]){1,0x81,0x82,2,0x83},5));
    assert(!f->connected);
    assert(!ahv_usb_controller_descriptors(c,1) && f->connected);
    assert(!ahv_usb_controller_configuration(c,1));
    assert(!ahv_usb_controller_activate(c,0x83,2,64,0));
}
int main(void)
{
    AhvUsbController c;Fixture f;initialize(&c,&f);admission(&c,&f);
    Request r={.count=65},next={.count=1};uint8_t bytes[64];uint32_t count=0;
    assert(!ahv_usb_controller_submit(&c,0x83,&r,65,0,0));
    assert(r.prepared==1 && !r.completed && ahv_usb_pending(&c.transfers)==1);
    assert(!ahv_usb_next_in(&c.transfers,0x83,bytes,sizeof(bytes),&count) && count==64);
    assert(!r.completed && !r.actual);
    assert(!ahv_usb_in_acked(&c.transfers,0x83) && !r.completed);
    assert(!ahv_usb_next_in(&c.transfers,0x83,bytes,sizeof(bytes),&count) && count==1);
    assert(!ahv_usb_in_acked(&c.transfers,0x83) && r.completed==1 && r.actual==65);
    assert(!ahv_usb_controller_stage_address(&c,42) && f.staged==42 && !f.applied);
    assert(ahv_usb_controller_apply_address(&c,43)==AHV_USB_ARGUMENT && !f.applied);
    assert(!ahv_usb_controller_apply_address(&c,42) && f.applied==42);
    assert(!ahv_usb_controller_stall(&c,0x83,1));
    assert(ahv_usb_controller_halted(&c,0x83)==1);
    assert(!ahv_usb_controller_stall(&c,0x83,0));
    assert(!ahv_usb_controller_submit(&c,0x83,&next,1,0,0));
    f.resubmit=&r;f.fail_flush=1;
    assert(ahv_usb_controller_stop(&c,AHV_USB_CANCELLED)==AHV_USB_IO);
    assert(!next.completed && ahv_usb_pending(&c.transfers)==1);
    f.fail_flush=0;
    assert(!ahv_usb_controller_stop(&c,AHV_USB_CANCELLED));
    assert(next.completed==1 && next.status==AHV_USB_CANCELLED && !next.actual);
    assert(!ahv_usb_pending(&c.transfers) && !f.connected);

    initialize(&c,&f);
    AhvUsbPipePlan bad[5]={{0,2,0,64},{1,2,0,64},{1,3,64,1024},{0,2,0,64},{1,2,0,64}};
    uint8_t ids[5]={9,9,9,9,9};
    assert(ahv_usb_controller_plan(&c,bad,5,ids,5)==AHV_USB_UNSUPPORTED);
    for(unsigned i=0;i<5;++i)assert(ids[i]==9);
    assert(!c.planned && !c.descriptors_ready && !f.connected);
    initialize(&c,&f);admission(&c,&f);f.speed=2;
    assert(ahv_usb_controller_reconcile(&c)==AHV_USB_NOT_READY && !f.connected);
    f.speed=1;assert(!ahv_usb_controller_reconcile(&c) && f.connected);
    f.fail_enable=1;
    assert(ahv_usb_controller_activate(&c,0x82,3,64,64)==AHV_USB_IO && !f.connected);
    assert(!c.transfers.endpoints[AHV_USB_ENDPOINTS+2].active);

    uint8_t setup[8]={0x80,6,0,1,0,0,18,0};
    assert(ahv_usb_controller_setup_allowed(setup,8));
    setup[3]=6;assert(!ahv_usb_controller_setup_allowed(setup,8));
    setup[3]=7;assert(!ahv_usb_controller_setup_allowed(setup,8));
    setup[0]=0;setup[1]=3;setup[2]=2;setup[3]=0;
    assert(!ahv_usb_controller_setup_allowed(setup,8));
    assert(!ahv_usb_controller_setup_allowed(setup,7));
    puts("SYNTHETIC_USB_NATIVE_CONTROLLER_PASS");return 0;
}
