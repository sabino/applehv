/* SPDX-License-Identifier: MIT */
/* Original scheduler/reference fixture. Numeric fingerprints are interposed;
 * actual firmware guards are independently checked in the private receipt.
 * No Apple execution, elapsed scheduler guarantee or drained-worker claim. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_timer.h"
#include "native_transport.h"
#include "native_publication.h"
#define OWNER ((void *)(uintptr_t)0xc3000000u)
#define LOOP ((void *)(uintptr_t)0xc3100000u)
#define TIMER ((void *)(uintptr_t)0xc3200000u)
#define GATE ((void *)(uintptr_t)0xc3300000u)
#define OWNER_VT ((void *)(uintptr_t)0xc3400000u)
#define TIMER_VT ((void *)(uintptr_t)0xc01fb66cu)
#define LOOP_VT ((void *)(uintptr_t)0xc01fadccu)
static const struct {uint32_t address,bytes,crc;} expected[]={
    {0xc018bc5c,64,0x3eb2066d},{0xc018ba64,20,0xaabac072},
    {0xc018bb5c,64,0xe7fd0318},{0xc018bb14,72,0x574dd103},
    {0xc01891e6,30,0xa33d6eea},{0xc0189204,30,0x4cff05d4},
    {0xc0189334,24,0x644cae96},{0xc018bf04,92,0x54a1bb88},
    {0xc0069648,56,0x41d70e4c},{0xc001abd8,16,0xb88b2b93},
    {0xc006b0f0,252,0x8f7cbf1c},{0xc015a64c,32,0xe2b7eea5},
    {0xc015a63e,32,0xb1a38ab4},{0xc0189b96,32,0x6ae864c2},
    {0xc01fb66c,192,0xbb33215f},{0xc01fadcc,152,0x38c49592},
    {0xc018a5cc,236,0xc2f474fd},{0xc017511c,48,0x08767063},
    {0xc01750c0,32,0x31ebf835}
};
static uint32_t psr=0x13;
static unsigned irq_depth,gate_depth,highest_gate,guard_reads,in_interrupt_calls;
static unsigned owner_refs=1,loop_refs=1,timer_refs,factories,add_calls,remove_calls;
static unsigned arms,cancels,disables,polls,pending,dispatched,enabled=1,attached;
static int bad_guard=-1,interrupt_context,context_error,bad_loop,bad_owner_method;
static int factory_null,bad_timer,bad_callout,bad_expansion,add_error,remove_error;
static int add_applies,arm_error,arm_applies,gate_error,poll_error;
static int gate_disabled;
static uint64_t now_ns=1000000;
static void (*saved_action)(void *,void *);
static AhvUsbNativeTransportReport transport;

uint32_t ahv_usb_timer_test_psr(void){return psr;}
uint32_t ahv_usb_timer_test_lock(void)
{uint32_t before=psr;psr|=0x80;++irq_depth;return before;}
void ahv_usb_timer_test_unlock(uint32_t before)
{assert(irq_depth);--irq_depth;psr=before;}
uint32_t ahv_usb_timer_test_crc(uintptr_t address,uint32_t bytes)
{
    ++guard_reads;
    for(unsigned i=0;i<sizeof(expected)/sizeof(expected[0]);++i)
        if(address==expected[i].address && bytes==expected[i].bytes)
            return expected[i].crc^((int)i==bad_guard?1u:0u);
    assert(!"Unexpected numeric guard");return 0;
}
uintptr_t ahv_usb_timer_test_word(void *p,unsigned offset)
{
    if(p==OWNER) {
        if(!offset)return (uintptr_t)OWNER_VT;
        assert(offset==0x50);return (uintptr_t)GATE;
    }
    if(p==GATE){assert(offset==0x18);return bad_loop?0:(uintptr_t)LOOP;}
    if(p==LOOP){assert(!offset);return (uintptr_t)LOOP_VT;}
    if(p==OWNER_VT) {
        assert(offset==0x10 || offset==0x14);
        return offset==0x10?(bad_owner_method?0:0xc015a64du):0xc015a63fu;
    }
    if(p==LOOP_VT) {
        switch(offset){case 0x10:return 0xc015a64d;case 0x14:return 0xc015a63f;
            case 0x60:return 0xc01891e7;case 0x64:return 0xc0189205;default:assert(0);}
    }
    if(p==TIMER_VT) {
        switch(offset){case 0x10:return 0xc015a64d;case 0x14:return 0xc015a63f;
            case 0x68:return 0xc018ba25;case 0x6c:return 0xc018bb15;
            case 0x74:return 0xc0189b97;case 0x88:return 0xc018ba65;
            case 0xb4:return 0xc018bb5d;default:assert(0);}
    }
    assert(p==TIMER && timer_refs);
    switch(offset){case 0:return bad_timer?0:(uintptr_t)TIMER_VT;
        case 0xc:return (uintptr_t)OWNER;case 0x10:return (uintptr_t)saved_action;
        case 0x18:return attached?(uintptr_t)LOOP:0;
        case 0x24:return bad_callout?0:0xc3500000u;
        case 0x30:return bad_expansion?0:0xc3600000u;default:assert(0);}
    return 0;
}
uint8_t ahv_usb_timer_test_byte(void *p,unsigned offset)
{
    assert(offset==0x14);
    if(p==GATE)return (uint8_t)!gate_disabled;
    assert(p==TIMER && timer_refs);return (uint8_t)enabled;
}
int ahv_usb_timer_test_in_interrupt(void)
{++in_interrupt_calls;assert(!irq_depth && !(psr&0x80));return interrupt_context;}
int ahv_usb_timer_test_in_gate(void *p){assert(p==LOOP);return gate_depth!=0;}
void ahv_usb_timer_test_retain(void *p)
{assert(gate_depth && !irq_depth);if(p==OWNER)++owner_refs;else{assert(p==LOOP);++loop_refs;}}
void ahv_usb_timer_test_release(void *p)
{
    assert(gate_depth && !irq_depth && !timer_refs && !pending && !dispatched);
    if(p==OWNER){assert(owner_refs==2);--owner_refs;}
    else{assert(p==LOOP && loop_refs==2);--loop_refs;}
}
void *ahv_usb_timer_test_factory(void *p,void (*action)(void *,void *))
{
    assert(gate_depth && !irq_depth && p==OWNER && owner_refs==2 && loop_refs==2);
    ++factories;if(factory_null)return 0;saved_action=action;timer_refs=1;return TIMER;
}
int ahv_usb_timer_test_add(void *l,void *t)
{
    ++add_calls;assert(gate_depth && l==LOOP && t==TIMER && timer_refs==1);
    if(!add_error || add_applies){attached=1;++timer_refs;}return add_error;
}
int ahv_usb_timer_test_remove(void *l,void *t)
{
    ++remove_calls;assert(gate_depth && l==LOOP && t==TIMER && attached && timer_refs>=2);
    if(remove_error)return remove_error;
    attached=0;--timer_refs;return 0;
}
int ahv_usb_timer_test_set_ms(void *p,uint32_t ms)
{
    ++arms;assert(gate_depth && !irq_depth && p==TIMER && ms==1 && attached && enabled);
    if(!arm_error || arm_applies) {
        assert(!pending);pending=1;++timer_refs;++loop_refs;
    }
    return arm_error;
}
void ahv_usb_timer_test_cancel(void *p)
{
    ++cancels;assert(gate_depth && p==TIMER && timer_refs);
    if(pending){pending=0;--timer_refs;--loop_refs;} /* Not a dispatched worker. */
}
void ahv_usb_timer_test_disable(void *p)
{++disables;assert(gate_depth && p==TIMER && timer_refs);enabled=0;}
void *ahv_usb_timer_test_get_loop(void *p)
{assert(p==TIMER && timer_refs);return attached?LOOP:0;}
uint64_t ahv_usb_timer_test_now_ns(void)
{assert(gate_depth && !irq_depth && !interrupt_context);return now_ns;}
static void logger(const char *format,...){assert(format);}
int ahv_usb_native_controller_timer_context(void **o,void **l)
{
    assert(!irq_depth && !(psr&0x80) && !interrupt_context);
    if(context_error)return context_error;
    *o=OWNER;*l=LOOP;return 0; /* Borrowed, no implicit retain. */
}
int ahv_usb_native_controller_serialized(int (*callback)(void *),void *context)
{
    assert(!irq_depth && !(psr&0x80) && !interrupt_context);
    if(gate_error)return gate_error;
    ++gate_depth;if(gate_depth>highest_gate)highest_gate=gate_depth;
    int rc=callback(context);--gate_depth;return rc;
}
static int packet_action(void *unused)
{(void)unused;assert(gate_depth>=3 && !irq_depth);++polls;now_ns+=150000;return poll_error;}
int ahv_usb_native_transport_poll(void)
{return ahv_usb_native_controller_serialized(packet_action,0);}
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void){return &transport;}
static int start(void)
{return ahv_usb_native_timer_start(logger,"7E18",AHV_USB_TIMER_KERNEL_SHA256);}
static const AhvUsbNativeTimerReport *status(void){return ahv_usb_native_timer_report();}
static void dispatch(void)
{assert(pending && !dispatched);pending=0;dispatched=1;}
static void run_worker(void *callback_owner)
{
    assert(dispatched && saved_action && timer_refs && owner_refs>=2 && loop_refs>=3);
    ++gate_depth;saved_action(callback_owner,TIMER);--gate_depth;
    dispatched=0;--timer_refs;--loop_refs;
}
static void fire(void)
{dispatch();run_worker(OWNER);}
static void retained(void)
{
    assert(status()->owned && status()->owner_retained && status()->loop_retained);
    assert(timer_refs>=1 && owner_refs==2 && loop_refs>=2);
}
int main(int argc,char **argv)
{
    assert(argc==2);const char *scenario=argv[1];
    if(!strncmp(scenario,"guard-",6)) {
        bad_guard=atoi(scenario+6);assert(bad_guard>=0 && bad_guard<19);
        assert(start()==AHV_USB_UNSUPPORTED && guard_reads==(unsigned)bad_guard+1);
        assert(!factories && !in_interrupt_calls && owner_refs==1 && loop_refs==1);
    } else if(!strcmp(scenario,"identity")) {
        assert(ahv_usb_native_timer_start(logger,"4A102",AHV_USB_TIMER_KERNEL_SHA256)==AHV_USB_ARGUMENT);
        assert(ahv_usb_native_timer_start(logger,"7E18","incorrect")==AHV_USB_ARGUMENT);
        assert(!guard_reads && !factories && !in_interrupt_calls);
        assert(!ahv_usb_native_timer_cleanup() && !in_interrupt_calls);
    } else if(!strcmp(scenario,"irq")) {
        psr=0x93;assert(start()==AHV_USB_NOT_READY && !in_interrupt_calls && !factories);psr=0x13;
    } else if(!strcmp(scenario,"interrupt-stack")) {
        interrupt_context=1;assert(start()==AHV_USB_NOT_READY && in_interrupt_calls==1 && !factories);
        interrupt_context=0;
    } else if(!strcmp(scenario,"context")) {
        context_error=AHV_USB_NOT_READY;assert(start()==context_error && !factories);
        assert(!ahv_usb_native_timer_cleanup() && owner_refs==1 && loop_refs==1);
    } else if(!strcmp(scenario,"loop") || !strcmp(scenario,"owner-method")) {
        if(!strcmp(scenario,"loop"))bad_loop=1;else bad_owner_method=1;
        assert(start()==AHV_USB_NOT_READY && !factories && owner_refs==1 && loop_refs==1);
    } else if(!strcmp(scenario,"factory-null")) {
        factory_null=1;assert(start()==AHV_USB_IO && factories==1 && !timer_refs);
        assert(owner_refs==1 && loop_refs==1 && !ahv_usb_native_timer_cleanup());
    } else if(!strcmp(scenario,"expansion-null") || !strcmp(scenario,"callout-null") ||
              !strcmp(scenario,"timer-vtable")) {
        if(!strcmp(scenario,"expansion-null"))bad_expansion=1;
        else if(!strcmp(scenario,"callout-null"))bad_callout=1;else bad_timer=1;
        assert(start()==AHV_USB_IO && !arms && !add_calls);retained();
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_NOT_READY && !cancels && !disables);
    } else if(!strcmp(scenario,"add-failure") || !strcmp(scenario,"add-applied-failure")) {
        add_error=AHV_USB_IO;add_applies=!strcmp(scenario,"add-applied-failure");
        assert(start()==AHV_USB_IO && !arms && status()->attached==(unsigned)add_applies);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !attached);retained();
    } else if(!strcmp(scenario,"first-arm-failure")) {
        arm_error=AHV_USB_IO;arm_applies=1;assert(start()==AHV_USB_IO && pending);retained();
        dispatch();assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !attached);
        run_worker(OWNER);assert(!polls && !pending && timer_refs==1);retained();
    } else if(!strcmp(scenario,"cadence")) {
        assert(!start() && pending && status()->armed && !status()->callbacks);
        fire();now_ns=2500000;fire();now_ns=10000000;fire();
        assert(polls==3 && status()->callbacks==3 && highest_gate==3 && arms==4);
        assert(status()->interval_samples==2 && status()->min_interval_ns==1500000);
        assert(status()->max_interval_ns==7500000 && status()->total_interval_ns==9000000);
        assert(status()->max_callback_ns==150000 && status()->below_two_ms==1 && status()->five_ms_or_more==1);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !pending && !attached && timer_refs==1);
        retained();assert(start()==AHV_USB_BUSY);
    } else if(!strcmp(scenario,"waiting-worker")) {
        assert(!start());dispatch();assert(dispatched && !pending);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !attached && dispatched);
        retained();run_worker(OWNER);
        assert(!polls && !pending && status()->late_callbacks==1 && timer_refs==1);retained();
    } else if(!strcmp(scenario,"rearm-failure")) {
        assert(!start());arm_error=AHV_USB_IO;arm_applies=1;fire();
        assert(polls==1 && status()->stopping && status()->error==AHV_USB_IO && pending);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !pending);retained();
    } else if(!strcmp(scenario,"poll-failure") || !strcmp(scenario,"parent-stopping") ||
              !strcmp(scenario,"parent-uncertain")) {
        assert(!start());
        if(!strcmp(scenario,"poll-failure"))poll_error=AHV_USB_IO;
        else if(!strcmp(scenario,"parent-stopping")){poll_error=AHV_USB_NOT_READY;transport.stopping=1;}
        else transport.connection_uncertain=1;
        fire();assert(polls==1 && !pending && status()->stopping && arms==1);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else if(!strcmp(scenario,"pending-descriptors")) {
        assert(!start());poll_error=AHV_USB_NOT_READY;fire();
        assert(polls==1 && pending && !status()->stopping && !status()->error && arms==2);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else if(!strcmp(scenario,"remove-failure")) {
        assert(!start());remove_error=AHV_USB_IO;
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_IO && attached && !pending && !enabled);
        retained();remove_error=0;assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY && !attached);retained();
    } else if(!strcmp(scenario,"callback-context")) {
        assert(!start());interrupt_context=1;
        fire();interrupt_context=0;
        assert(!polls && !pending && status()->context_failures==1 && status()->stopping);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else if(!strcmp(scenario,"wrong-callback-owner")) {
        assert(!start());dispatch();run_worker(0);
        assert(!polls && !pending && status()->context_failures==1 && status()->stopping);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else if(!strcmp(scenario,"gate-loss")) {
        assert(!start());gate_error=AHV_USB_NOT_READY;fire();
        assert(!polls && !pending && status()->gate_failures==1 && status()->stopping);
        gate_error=0;assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else if(!strcmp(scenario,"timer-takeover")) {
        assert(!start());bad_expansion=1;fire();
        assert(!polls && !pending && status()->stopping);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_NOT_READY && !cancels);retained();
    } else if(!strcmp(scenario,"disabled-gate")) {
        assert(!start());gate_disabled=1;fire();
        assert(!polls && !pending && status()->stopping && status()->gate_failures==1);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_NOT_READY && !cancels);retained();
    } else if(!strcmp(scenario,"disabled-source")) {
        assert(!start());enabled=0;fire();
        assert(!polls && !pending && status()->stopping && status()->gate_failures==1);
        assert(ahv_usb_native_timer_cleanup()==AHV_USB_BUSY);retained();
    } else assert(!"Unknown timer fixture scenario");
    assert(!irq_depth && !gate_depth && psr==0x13);
    puts("SYNTHETIC_USB_NATIVE_TIMER_PASS");return 0;
}
