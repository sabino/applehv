/* SPDX-License-Identifier: MIT */
/* Original exact-7E18 one-shot poll adapter. Numeric ABI and lifetime evidence
 * are in the separate timer draft; no Apple source, text patch or IRQ poll. */
#include "native_timer.h"
#include "native_transport.h"
#include "native_publication.h"
extern int ahv_usb_native_controller_timer_context(void **,void **);
#define FACTORY 0xc018bc5du
#define SET_MS 0xc018ba65u
#define CANCEL 0xc018bb5du
#define DISABLE 0xc018bb15u
#define ADD 0xc01891e7u
#define REMOVE 0xc0189205u
#define IN_GATE 0xc0189335u
#define IN_INTERRUPT 0xc0069649u
#define UPTIME 0xc001abd9u
#define TO_NS 0xc006b0f1u
#define RETAIN 0xc015a64du
#define RELEASE 0xc015a63fu
#define GET_LOOP 0xc0189b97u
#define TIMER_VTABLE 0xc01fb66cu
#define LOOP_VTABLE 0xc01fadccu
static const struct {uint32_t address,bytes,crc;} guards[]={
    {0xc018bc5c,64,0x3eb2066d},{0xc018ba64,20,0xaabac072},
    {0xc018bb5c,64,0xe7fd0318},{0xc018bb14,72,0x574dd103},
    {0xc01891e6,30,0xa33d6eea},{0xc0189204,30,0x4cff05d4},
    {0xc0189334,24,0x644cae96},{0xc018bf04,92,0x54a1bb88},
    {0xc0069648,56,0x41d70e4c},{0xc001abd8,16,0xb88b2b93},
    {0xc006b0f0,252,0x8f7cbf1c},{0xc015a64c,32,0xe2b7eea5},
    {0xc015a63e,32,0xb1a38ab4},{0xc0189b96,32,0x6ae864c2},
    {TIMER_VTABLE,192,0xbb33215f},{LOOP_VTABLE,152,0x38c49592},
    {0xc018a5cc,236,0xc2f474fd},{0xc017511c,48,0x08767063},
    {0xc01750c0,32,0x31ebf835}
};
static AhvUsbNativeTimerReport report={.abi_version=1,.bytes=sizeof(report)};
static void *owner,*loop,*timer;
static AhvUsbPrint print;
static unsigned busy,attempted,trusted_timer;
static void timer_action(void *,void *);

#ifdef AHV_USB_TIMER_HOST_TEST
extern uint32_t ahv_usb_timer_test_psr(void);
extern uint32_t ahv_usb_timer_test_lock(void);
extern void ahv_usb_timer_test_unlock(uint32_t);
extern uint32_t ahv_usb_timer_test_crc(uintptr_t,uint32_t);
extern uintptr_t ahv_usb_timer_test_word(void *,unsigned);
extern uint8_t ahv_usb_timer_test_byte(void *,unsigned);
extern int ahv_usb_timer_test_in_interrupt(void);
extern int ahv_usb_timer_test_in_gate(void *);
extern void ahv_usb_timer_test_retain(void *);
extern void ahv_usb_timer_test_release(void *);
extern void *ahv_usb_timer_test_factory(void *,void (*)(void *,void *));
extern int ahv_usb_timer_test_add(void *,void *);
extern int ahv_usb_timer_test_remove(void *,void *);
extern int ahv_usb_timer_test_set_ms(void *,uint32_t);
extern void ahv_usb_timer_test_cancel(void *);
extern void ahv_usb_timer_test_disable(void *);
extern void *ahv_usb_timer_test_get_loop(void *);
extern uint64_t ahv_usb_timer_test_now_ns(void);
#else
#define CALL(a,t) ((t)(uintptr_t)(a))
static uint32_t ahv_usb_timer_test_psr(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v;}
static uint32_t ahv_usb_timer_test_lock(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr\n cpsid i":"=r"(v)::"memory");return v;}
static void ahv_usb_timer_test_unlock(uint32_t v)
{__asm__ volatile("dsb sy\n msr cpsr_c,%0"::"r"(v):"memory");}
static uint32_t ahv_usb_timer_test_crc(uintptr_t address,uint32_t n)
{
    const volatile uint8_t *p=(const volatile uint8_t *)address;uint32_t v=~0u;
    while(n--){v^=*p++;for(unsigned b=0;b<8;++b)v=(v>>1)^((0u-(v&1u))&0xedb88320u);}
    return ~v;
}
static uintptr_t ahv_usb_timer_test_word(void *p,unsigned offset)
{return *(uint32_t *)((uint8_t *)p+offset);}
static uint8_t ahv_usb_timer_test_byte(void *p,unsigned offset)
{return *((uint8_t *)p+offset);}
static int ahv_usb_timer_test_in_interrupt(void)
{return CALL(IN_INTERRUPT,int (*)(void))();}
static int ahv_usb_timer_test_in_gate(void *p)
{return CALL(IN_GATE,int (*)(void *))(p);}
static void ahv_usb_timer_test_retain(void *p)
{CALL(RETAIN,void (*)(void *))(p);}
static void ahv_usb_timer_test_release(void *p)
{CALL(RELEASE,void (*)(void *))(p);}
static void *ahv_usb_timer_test_factory(void *p,void (*action)(void *,void *))
{return CALL(FACTORY,void *(*)(void *,void (*)(void *,void *)))(p,action);}
static int ahv_usb_timer_test_add(void *l,void *t)
{return CALL(ADD,int (*)(void *,void *))(l,t);}
static int ahv_usb_timer_test_remove(void *l,void *t)
{return CALL(REMOVE,int (*)(void *,void *))(l,t);}
static int ahv_usb_timer_test_set_ms(void *t,uint32_t ms)
{return CALL(SET_MS,int (*)(void *,uint32_t))(t,ms);}
static void ahv_usb_timer_test_cancel(void *t)
{CALL(CANCEL,void (*)(void *))(t);}
static void ahv_usb_timer_test_disable(void *t)
{CALL(DISABLE,void (*)(void *))(t);}
static void *ahv_usb_timer_test_get_loop(void *t)
{return CALL(GET_LOOP,void *(*)(void *))(t);}
static uint64_t ahv_usb_timer_test_now_ns(void)
{
    uint64_t absolute=0,ns=0;CALL(UPTIME,void (*)(uint64_t *))(&absolute);
    CALL(TO_NS,void (*)(uint64_t,uint64_t *))(absolute,&ns);return ns;
}
#endif
static int equal(const char *a,const char *b)
{if(!a || !b)return 0;while(*a && *a==*b){++a;++b;}return *a==*b;}
static int pointer(const void *p)
{return (uintptr_t)p>=0xc0000000u && (uintptr_t)p<=UINTPTR_MAX-0x100u && !((uintptr_t)p&3u);}
static int fingerprints(void)
{
    for(unsigned i=0;i<sizeof(guards)/sizeof(guards[0]);++i)
        if(ahv_usb_timer_test_crc(guards[i].address,guards[i].bytes)!=guards[i].crc)return 0;
    return 1;
}
static int normal_thread(void)
{
    uint32_t psr=ahv_usb_timer_test_psr();
    return report.guards_valid && !(psr&0x80) && (psr&0x1f)==0x13 &&
        !ahv_usb_timer_test_in_interrupt();
}
static int begin(void)
{
    if(!normal_thread())return AHV_USB_NOT_READY;
    uint32_t token=ahv_usb_timer_test_lock();int rc=busy?AHV_USB_BUSY:0;
    if(!rc)busy=1;
    ahv_usb_timer_test_unlock(token);return rc;
}
static int finish(int rc)
{uint32_t token=ahv_usb_timer_test_lock();busy=0;ahv_usb_timer_test_unlock(token);return rc;}
static uintptr_t method(void *p,unsigned offset)
{
    uintptr_t table=ahv_usb_timer_test_word(p,0);
    return pointer((void *)table)?ahv_usb_timer_test_word((void *)table,offset):0;
}
static int context_valid(void)
{
    void *current_owner=0,*current_loop=0;
    if(ahv_usb_native_controller_timer_context(&current_owner,&current_loop) ||
       current_owner!=owner || current_loop!=loop || !pointer(owner) || !pointer(loop))return 0;
    uintptr_t gate=ahv_usb_timer_test_word(owner,0x50);
    return pointer((void *)gate) && ahv_usb_timer_test_byte((void *)gate,0x14) &&
        ahv_usb_timer_test_word((void *)gate,0x18)==(uintptr_t)loop &&
        ahv_usb_timer_test_word(loop,0)==LOOP_VTABLE && method(owner,0x10)==RETAIN &&
        method(owner,0x14)==RELEASE && method(loop,0x10)==RETAIN &&
        method(loop,0x14)==RELEASE && method(loop,0x60)==ADD && method(loop,0x64)==REMOVE;
}
static int timer_valid(int attached)
{
    return pointer(timer) && ahv_usb_timer_test_word(timer,0)==TIMER_VTABLE &&
        ahv_usb_timer_test_word(timer,0xc)==(uintptr_t)owner &&
        ahv_usb_timer_test_word(timer,0x10)==(uintptr_t)timer_action &&
        pointer((void *)ahv_usb_timer_test_word(timer,0x24)) &&
        pointer((void *)ahv_usb_timer_test_word(timer,0x30)) &&
        method(timer,0x10)==RETAIN && method(timer,0x14)==RELEASE &&
        method(timer,0x68)==0xc018ba25u && method(timer,0x6c)==DISABLE &&
        method(timer,0x74)==GET_LOOP && method(timer,0x88)==SET_MS && method(timer,0xb4)==CANCEL &&
        ahv_usb_timer_test_word(timer,0x18)==(attached?(uintptr_t)loop:0);
}
static int arm(void)
{
    if(report.stopping || !trusted_timer || !timer_valid(1) ||
       !ahv_usb_timer_test_byte(timer,0x14))return AHV_USB_NOT_READY;
    ++report.arm_requests;int rc=ahv_usb_timer_test_set_ms(timer,1);report.arm_error=rc;
    if(!rc)report.armed=1;
    else {report.stopping=1;report.error=rc;}
    return rc;
}
static int start_action(void *unused)
{
    (void)unused;
    if(!normal_thread() || !context_valid() || !ahv_usb_timer_test_in_gate(loop))
        return AHV_USB_NOT_READY;
    ahv_usb_timer_test_retain(owner);report.owner_retained=1;
    ahv_usb_timer_test_retain(loop);report.loop_retained=1;
    timer=ahv_usb_timer_test_factory(owner,timer_action);
    if(!timer) {
        ahv_usb_timer_test_release(loop);report.loop_retained=0;
        ahv_usb_timer_test_release(owner);report.owner_retained=0;return AHV_USB_IO;
    }
    report.owned=1;
    if(!timer_valid(0) || !ahv_usb_timer_test_byte(timer,0x14))return AHV_USB_IO;
    trusted_timer=1;int rc=ahv_usb_timer_test_add(loop,timer);
    report.attached=ahv_usb_timer_test_word(timer,0x18)==(uintptr_t)loop;
    if(rc)return rc;
    if(!timer_valid(1) || ahv_usb_timer_test_get_loop(timer)!=loop)return AHV_USB_IO;
    return arm();
}
int ahv_usb_native_timer_start(AhvUsbPrint logger,const char *build,const char *sha)
{
    if(!logger || !equal(build,"7E18") || !equal(sha,AHV_USB_TIMER_KERNEL_SHA256))
        return AHV_USB_ARGUMENT;
    if(attempted || busy || report.owned)return AHV_USB_BUSY;
    if(!fingerprints())return AHV_USB_UNSUPPORTED;
    report.guards_valid=1;int rc=begin();if(rc)return rc;
    if(attempted || report.owned)return finish(AHV_USB_BUSY);
    print=logger;attempted=1;report.attempts=1;report.requested_interval_ms=1;
    rc=ahv_usb_native_controller_timer_context(&owner,&loop);
    if(!rc)rc=ahv_usb_native_controller_serialized(start_action,0);
    if(rc){report.error=rc;report.stopping=1;}
    else print("AHV_USB_NATIVE_TIMER attached actual family loop; one-shot request=1ms; cadence unmeasured\n");
    return finish(rc);
}
static void record_interval(uint64_t now)
{
    if(!report.callbacks) {report.first_callback_ns=now;report.last_callback_ns=now;return;}
    if(now<report.last_callback_ns){report.error=AHV_USB_IO;report.stopping=1;return;}
    uint64_t interval=now-report.last_callback_ns;report.last_callback_ns=now;
    if(!report.interval_samples || interval<report.min_interval_ns)report.min_interval_ns=interval;
    if(interval>report.max_interval_ns)report.max_interval_ns=interval;
    if(UINT64_MAX-report.total_interval_ns>=interval)report.total_interval_ns+=interval;
    else {report.error=AHV_USB_IO;report.stopping=1;}
    ++report.interval_samples;
    if(interval<500000)++report.below_half_ms;
    else if(interval<1000000)++report.below_one_ms;
    else if(interval<2000000)++report.below_two_ms;
    else if(interval<5000000)++report.below_five_ms;
    else ++report.five_ms_or_more;
}
static int callback_action(void *unused)
{
    (void)unused;
    if(report.stopping){++report.late_callbacks;return 0;}
    if(!context_valid() || !ahv_usb_timer_test_in_gate(loop) || !timer_valid(1) ||
       !ahv_usb_timer_test_byte(timer,0x14)) {
        ++report.gate_failures;report.stopping=1;report.error=AHV_USB_NOT_READY;return report.error;
    }
    ++report.callback_active;report.armed=0;
    uint64_t before=ahv_usb_timer_test_now_ns();record_interval(before);++report.callbacks;
    int rc=report.stopping?report.error:ahv_usb_native_transport_poll();
    if(!report.stopping)++report.polls;
    const AhvUsbNativeTransportReport *p=ahv_usb_native_transport_report();
    uint64_t after=ahv_usb_timer_test_now_ns();
    if(after<before){rc=AHV_USB_IO;report.stopping=1;}
    else if(after-before>report.max_callback_ns)report.max_callback_ns=after-before;
    if((rc && rc!=AHV_USB_NOT_READY) || p->stopping || p->error || p->connection_uncertain) {
        report.error=rc?rc:p->error?p->error:AHV_USB_NOT_READY;report.stopping=1;
    }
    if(!report.stopping)rc=arm();
    --report.callback_active;return rc;
}
static void timer_action(void *actual_owner,void *actual_timer)
{
    /* This action is already in the loop gate in this exact firmware. The
     * publication wrapper verifies the same owner/loop and reenters that
     * recursive gate; no second thread touches the indexed controller. */
    if(actual_owner!=owner || actual_timer!=timer || !normal_thread()) {
        uint32_t token=ahv_usb_timer_test_lock();++report.context_failures;
        report.stopping=1;report.error=AHV_USB_NOT_READY;
        ahv_usb_timer_test_unlock(token);return;
    }
    if(!report.stopping && !context_valid()) {
        ++report.gate_failures;report.stopping=1;report.error=AHV_USB_NOT_READY;return;
    }
    int rc=ahv_usb_native_controller_serialized(callback_action,0);
    if(rc && rc!=AHV_USB_NOT_READY && !report.error)report.error=rc;
    if(rc && !report.callback_active && !report.stopping) {
        ++report.gate_failures;report.error=rc;report.stopping=1;
    }
}
static int cleanup_action(void *unused)
{
    (void)unused;report.stopping=1;
    if(!report.owned)return 0;
    if(!trusted_timer || !normal_thread() || !context_valid() ||
       !ahv_usb_timer_test_in_gate(loop) || !timer_valid(report.attached!=0))
        return AHV_USB_NOT_READY;
    /* cancel is void and not a join. Keep even the detached creator reference,
     * both extra object references and all callback state until reboot. */
    ++report.cancel_requests;ahv_usb_timer_test_cancel(timer);
    ahv_usb_timer_test_disable(timer);report.armed=0;
    if(ahv_usb_timer_test_byte(timer,0x14))return AHV_USB_IO;
    if(report.attached) {
        int rc=ahv_usb_timer_test_remove(loop,timer);report.remove_error=rc;
        report.attached=ahv_usb_timer_test_word(timer,0x18)==(uintptr_t)loop;
        if(rc)return rc;
        if(ahv_usb_timer_test_get_loop(timer) || ahv_usb_timer_test_word(timer,0x18))
            return AHV_USB_IO;
    }
    return AHV_USB_BUSY;
}
int ahv_usb_native_timer_cleanup(void)
{
    /* A disabled production module has no references, scheduled work or
     * borrowed context to touch. Its empty cleanup needs no kernel ABI call. */
    if(!attempted && !report.owned && !owner && !loop && !timer)return 0;
    int rc=begin();if(rc)return rc;
    if(!attempted || !report.owned){report.stopping=1;return finish(0);}
    if(!context_valid()) {
        report.stopping=1;report.cleanup_error=AHV_USB_NOT_READY;
        return finish(AHV_USB_NOT_READY);
    }
    rc=ahv_usb_native_controller_serialized(cleanup_action,0);
    report.cleanup_error=rc;return finish(rc);
}
const AhvUsbNativeTimerReport *ahv_usb_native_timer_report(void){return &report;}
