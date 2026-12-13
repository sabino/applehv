/* SPDX-License-Identifier: MIT */
/* Explicit finite hardware trial. Parent owns early watchdog, RTC F and COW.
 * No production entry calls this wrapper. Polling does not pet the watchdog. */
#include "native_transport.h"
#include "native_publication.h"
#include "trial_abi.h"
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && (AHV_USB_TRIAL_START_DELAY_SECONDS < 0 || AHV_USB_TRIAL_START_DELAY_SECONDS >= 80)
#error USB trial start delay must be 0 through 79 measured seconds
#endif
#ifndef AHV_USB_TRIAL_ACTIVE_SECONDS
#define AHV_USB_TRIAL_ACTIVE_SECONDS 80
#endif
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
/* Explicit reconnect diagnostics leave120s of the independently admitted600s
 * pet lease for setup/dump/recovery. Production/default bounds stay unchanged. */
#if AHV_USB_TRIAL_ACTIVE_SECONDS < 1 || AHV_USB_TRIAL_ACTIVE_SECONDS > 480
#error Reconnect trial active interval must be 1 through 480 measured seconds
#endif
#else
#if AHV_USB_TRIAL_ACTIVE_SECONDS < 1 || AHV_USB_TRIAL_ACTIVE_SECONDS > 300
#error USB trial active interval must be 1 through 300 measured seconds
#endif
#endif
#ifndef AHV_USB_TRIAL_SYNTHETIC_SERIAL
#error Trial requires an explicitly synthetic 40-hex USB serial
#endif
static AhvUsbPrint print;
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
#include "musb_pio.h"
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
_Static_assert(AHV_USB_TRIAL_TRACE_HEAD_LIMIT>=1 && AHV_USB_TRIAL_TRACE_HEAD_LIMIT<=AHV_EP0_TRACE_CAPACITY,
               "Diagnostic head limit must fit the retained trace");
#endif
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
_Static_assert(AHV_USB_TRIAL_TRACE_TAIL_LIMIT>=1 && AHV_USB_TRIAL_TRACE_TAIL_LIMIT<=AHV_EP0_TRACE_TAIL_CAPACITY,
               "Diagnostic tail limit must fit the retained trace");
#endif
extern int ahv_usb_native_controller_serialized(int (*)(void *),void *);
static unsigned trace_dumped;
typedef struct {
    const AhvMusbEp0Trace *head;
    const AhvMusbEp0TraceTail *tail;
    const AhvMusbPacketTrace *packets;
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    const AhvUsbReceiveEvidence *receive;
#endif
} TraceSnapshot;
static int trace_freeze(void *context)
{
    TraceSnapshot *r=context;
    r->head=ahv_musb_pio_ep0_trace_freeze();r->tail=ahv_musb_pio_ep0_trace_tail();
    r->packets=ahv_musb_pio_packet_trace();
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    r->receive=ahv_usb_native_receive_evidence_freeze();
#endif
    return 0;
}
#define TRACE_ROW_FIELDS "seq=%u tick=%08x/%08x poll=%u kind=%u src=%u reg=%02x valid=%u value=%08x aux=%08x rc=%d error=%d cg=%u ig=%u og=%u stage=%u state=%04x csr-valid=%u csr=%04x csr-tick=%08x/%08x address=%u/%u length=%u in=%u out=%u packet=%u\n"
static void trace_row(const char *format,const AhvMusbEp0TraceEvent *e)
{
    print(format,e->sequence,(uint32_t)(e->ticks>>32),(uint32_t)e->ticks,e->poll,
        e->kind,e->source,e->reg,e->value_valid,e->value,e->aux,e->result,e->error,
        e->control_generation,e->in_generation,e->out_generation,e->stage,e->state,
        e->csr_valid,e->csr,(uint32_t)(e->csr_ticks>>32),(uint32_t)e->csr_ticks,
        e->address,e->pending_address,e->length,e->in_bytes,e->out_bytes,e->packet_bytes);
}
static void trace_dump(void)
{
    if(trace_dumped || !print)return;
    trace_dumped=1;
    TraceSnapshot snapshot={0};
    int rc=ahv_usb_native_controller_serialized(trace_freeze,&snapshot);
#ifdef AHV_USB_KERNEL_DIAGNOSTIC_PREPARE_DUMP
    /* An independently guarded original observer prepares its bounded final
     * diagnostic outside the controller gate, before any dump formatting.
     * The USB wrapper itself never maps, arms or reloads the watchdog. */
    ((void (*)(void))(uintptr_t)AHV_USB_KERNEL_DIAGNOSTIC_PREPARE_DUMP)();
#endif
#ifdef AHV_USB_KERNEL_SNAPSHOT_DUMP
    /* The connect-boundary observer stores RAM only. Format it after leaving
     * the controller gate, alongside the finite frozen trace. Diagnostic only. */
    ((void (*)(AhvUsbPrint))(uintptr_t)AHV_USB_KERNEL_SNAPSHOT_DUMP)(print);
#endif
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
    ahv_usb_native_lockdown_connect_dump(print);
#endif
    const AhvMusbEp0Trace *r=snapshot.head;
    const AhvMusbEp0TraceTail *t=snapshot.tail;
    const AhvMusbPacketTrace *packets=snapshot.packets;
    if(rc || !r || r->abi_version!=1 || !r->frozen || r->count>r->capacity ||
       !t || t->abi_version!=1 || t->bytes!=sizeof(*t) ||
       t->capacity!=AHV_EP0_TRACE_TAIL_CAPACITY || t->count>t->capacity ||
       t->next>=t->capacity || t->first_error_valid>1u ||
       !packets || packets->abi_version!=1 || packets->bytes!=sizeof(*packets) ||
       packets->capacity!=AHV_MUSB_PACKET_TRACE_CAPACITY || packets->count>packets->capacity ||
       packets->attempted!=packets->count+packets->overflow) {
        print("AHV_USB_EP0_TRACE_UNAVAILABLE rc=%d frozen-under-gate=0\n",rc);return;
    }
    for(unsigned i=0;i<packets->count;++i)if(!packets->events[i].length || packets->events[i].length>64) {
        print("AHV_USB_EP0_TRACE_UNAVAILABLE rc=%d frozen-under-gate=0\n",AHV_USB_ARGUMENT);return;
    }
    /* No MMIO, family operation or logger runs under the command gate. The
     * finite capture has been frozen; no callback can mutate its records. */
    print("AHV_USB_EP0_TRACE_BEGIN abi=%u bytes=%u record=%u capacity=%u count=%u attempted=%u overflow=%u frozen=%u ticks-hz=24000000 observations=existing-plus-selected-snapshots\n",
        r->abi_version,r->bytes,(unsigned)sizeof(AhvMusbEp0TraceEvent),r->capacity,
        r->count,r->attempted,r->overflow,r->frozen);
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
    /* Format a bounded prefix; the retained RAM and original event sequence
     * remain intact. A row limit cannot bound a blocking logger's wall time. */
    unsigned head_printed=r->count<AHV_USB_TRIAL_TRACE_HEAD_LIMIT?r->count:AHV_USB_TRIAL_TRACE_HEAD_LIMIT;
    print("AHV_USB_EP0_TRACE_LIMIT total=%u printed=%u omitted=%u limit=%u truncation=%u scope=serialization-only\n",
        r->count,head_printed,r->count-head_printed,AHV_USB_TRIAL_TRACE_HEAD_LIMIT,r->count!=head_printed);
    for(unsigned i=0;i<head_printed;++i)
#else
    for(unsigned i=0;i<r->count;++i)
#endif
        trace_row("AHV_USB_EP0_TRACE " TRACE_ROW_FIELDS,&r->events[i]);
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
    print("AHV_USB_EP0_TRACE_END count=%u overflow=%u retained-total=%u omitted=%u truncation=%u\n",
        head_printed,r->overflow,r->count,r->count-head_printed,r->count!=head_printed);
#else
    print("AHV_USB_EP0_TRACE_END count=%u overflow=%u\n",r->count,r->overflow);
#endif
    /* Independent evidence, not a claim that overflowed rows were captured.
     * Duplicate sequence numbers across sections identify the same event. */
    print("AHV_USB_EP0_FIRST_ERROR_BEGIN count=%u in-head=%u\n",t->first_error_valid,
        t->first_error_valid && t->first_error.sequence<=r->count);
    if(t->first_error_valid)
        trace_row("AHV_USB_EP0_FIRST_ERROR " TRACE_ROW_FIELDS,&t->first_error);
    print("AHV_USB_EP0_FIRST_ERROR_END count=%u\n",t->first_error_valid);
    unsigned oldest=(t->next+t->capacity-t->count)%t->capacity;
    unsigned first=t->count?t->events[oldest].sequence:0;
    unsigned last=t->count?t->events[(t->next+t->capacity-1u)%t->capacity].sequence:0;
    unsigned gap=first>r->count+1u?first-r->count-1u:0;
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
    /* Retain the newest bounded suffix, including the last observed fault.
     * The original tail accounting remains explicit in the LIMIT record. */
    unsigned tail_printed=t->count<AHV_USB_TRIAL_TRACE_TAIL_LIMIT?t->count:AHV_USB_TRIAL_TRACE_TAIL_LIMIT;
    unsigned tail_omitted=t->count-tail_printed;
    print("AHV_USB_EP0_TAIL_LIMIT total=%u printed=%u omitted=%u limit=%u truncation=%u scope=serialization-only newest-suffix=1\n",
        t->count,tail_printed,tail_omitted,AHV_USB_TRIAL_TRACE_TAIL_LIMIT,tail_omitted!=0);
    oldest=(oldest+tail_omitted)%t->capacity;
    first=tail_printed?t->events[oldest].sequence:0;
    gap=first>r->count+1u?first-r->count-1u:0;
    print("AHV_USB_EP0_TAIL_BEGIN abi=%u bytes=%u record=%u capacity=%u count=%u first=%u last=%u head-gap=%u first-error-independent=1\n",
        t->abi_version,t->bytes,(unsigned)sizeof(AhvMusbEp0TraceEvent),t->capacity,
        tail_printed,first,last,gap);
    for(unsigned i=0;i<tail_printed;++i)
#else
    print("AHV_USB_EP0_TAIL_BEGIN abi=%u bytes=%u record=%u capacity=%u count=%u first=%u last=%u head-gap=%u first-error-independent=1\n",
        t->abi_version,t->bytes,(unsigned)sizeof(AhvMusbEp0TraceEvent),t->capacity,
        t->count,first,last,gap);
    for(unsigned i=0;i<t->count;++i)
#endif
        trace_row("AHV_USB_EP0_TAIL " TRACE_ROW_FIELDS,&t->events[(oldest+i)%t->capacity]);
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
    print("AHV_USB_EP0_TAIL_END count=%u first=%u last=%u retained-total=%u omitted=%u truncation=%u\n",
        tail_printed,first,last,t->count,tail_omitted,tail_omitted!=0);
#else
    print("AHV_USB_EP0_TAIL_END count=%u first=%u last=%u\n",t->count,first,last);
#endif
    print("AHV_USB_MUX_PACKET_BEGIN abi=%u bytes=%u record=%u capacity=%u count=%u attempted=%u overflow=%u eligible=expected1to64-copied-exact fifo-write-is-not-ack=1\n",
        packets->abi_version,packets->bytes,(unsigned)sizeof(AhvMusbPacketTraceEvent),
        packets->capacity,packets->count,packets->attempted,packets->overflow);
    for(unsigned i=0;i<packets->count;++i) {
        const AhvMusbPacketTraceEvent *e=&packets->events[i];
        char data[129];const char digits[]="0123456789abcdef";
        for(unsigned n=0;n<e->length;++n) {
            data[2u*n]=digits[e->data[n]>>4];data[2u*n+1u]=digits[e->data[n]&15u];
        }
        data[2u*e->length]=0;
        print("AHV_USB_MUX_PACKET seq=%u tick=%08x/%08x poll=%u ep=%02x direction=%u cg=%u generation=%u length=%u data=%s\n",
            e->sequence,(uint32_t)(e->ticks>>32),(uint32_t)e->ticks,e->poll,e->endpoint,
            e->direction,e->control_generation,e->endpoint_generation,e->length,data);
    }
    print("AHV_USB_MUX_PACKET_END count=%u overflow=%u\n",packets->count,packets->overflow);
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
    const AhvUsbReceiveEvidence *receive=snapshot.receive;
    if(receive && receive->frozen && receive->count<=AHV_USB_RECEIVE_EVIDENCE_RECORDS) {
#if defined(AHV_USB_RECEIVE_READBACK) && AHV_USB_RECEIVE_READBACK == 1
#define RECEIVE_SCOPE "source-only=0 descriptor-readback=1"
#else
#define RECEIVE_SCOPE "source-only=1 descriptor-readback=0"
#endif
        print("AHV_USB_RECEIVE_BEGIN abi=%u bytes=%u prepared=%u completed=%u count=%u overflow=%u active-overflow=%u unmatched=%u/%u " RECEIVE_SCOPE "\n",
            receive->abi_version,receive->bytes,receive->prepared,receive->completed,
            receive->count,receive->overflow,receive->active_overflow,
            receive->unmatched_writes,receive->unmatched_completions);
        for(unsigned i=0;i<receive->count;++i) {
            const AhvUsbReceiveRecord *e=&receive->records[i];
            print("AHV_USB_RECEIVE ordinal=%u ep=%02x requested=%u actual=%u source=%u fnv=%08x writes=%u flags=%u readback=%u status=%d synchronize=%d complete=%d\n",
                e->ordinal,e->endpoint,e->requested,e->actual,e->source_bytes,e->fnv1a,
                e->write_calls,e->flags,e->readback_bytes,e->status,e->synchronize_rc,e->complete_rc);
        }
        print("AHV_USB_RECEIVE_END count=%u\n",receive->count);
    }
#endif
}
#define TRACE_DUMP trace_dump
#else
#define TRACE_DUMP() ((void)0)
#endif
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
#if AHV_USB_TRIAL_NATIVE_TIMER != 1
#error Native USB timer trial must be explicitly selected with value 1
#endif
#include "native_timer.h"
extern int ahv_usb_native_controller_serialized(int (*)(void *),void *);
static unsigned timer_started;
static int timer_snapshot(void *context)
{
    *(AhvUsbNativeTimerReport *)context=*ahv_usb_native_timer_report();return 0;
}
#if defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
static void quiet_timer_report(const AhvUsbNativeTimerReport *t,int snapshot_rc)
{
    /* Capture under the stock gate, then print only after transport cleanup.
     * A failed snapshot is an error, not a fabricated zero cadence report. */
    if(snapshot_rc) {
        print("AHV_USB_TRANSPORT_TRIAL_TIMER_SNAPSHOT_FAULT rc=%d\n",snapshot_rc);return;
    }
    print("AHV_USB_TRANSPORT_TRIAL_TIMER callbacks=%u polls=%u intervals=%u lt500us=%u lt1ms=%u lt2ms=%u lt5ms=%u ge5ms=%u max-interval-ns=%08x/%08x max-poll-ns=%08x/%08x error=%d\n",
        t->callbacks,t->polls,t->interval_samples,t->below_half_ms,t->below_one_ms,
        t->below_two_ms,t->below_five_ms,t->five_ms_or_more,
        (uint32_t)(t->max_interval_ns>>32),(uint32_t)t->max_interval_ns,
        (uint32_t)(t->max_callback_ns>>32),(uint32_t)t->max_callback_ns,t->error);
}
#endif
static int trial_cleanup(void)
{
    int rc=ahv_usb_native_timer_cleanup();
    const AhvUsbNativeTimerReport *r=ahv_usb_native_timer_report();
    if(print)print("AHV_USB_TRANSPORT_TRIAL_TIMER_STOP rc=%d owned=%u attached=%u armed=%u stopping=%u owner-ref=%u loop-ref=%u retained-until-reset=1\n",
        rc,r->owned,r->attached,r->armed,r->stopping,r->owner_retained,r->loop_retained);
    /* BUSY after successful timer detach is deliberate lifetime retention.
     * Any other failure or live source keeps the real transport untouched. */
    if(rc && rc!=AHV_USB_BUSY)return rc;
    if(r->owned && (!r->stopping || r->attached || r->armed))return AHV_USB_NOT_READY;
    int transport=ahv_usb_native_transport_cleanup();return transport?transport:rc;
}
#define TRIAL_CLEANUP trial_cleanup
#else
#define TRIAL_CLEANUP ahv_usb_native_transport_cleanup
#endif
static uint64_t first;
static unsigned attempted,finished,polls;
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
static uint32_t last_pending=UINT32_MAX,last_connected=UINT32_MAX;
static uint32_t last_reset,last_setup;
#endif
#ifdef AHV_USB_TRANSPORT_TRIAL_HOST_TEST
extern uint64_t ahv_usb_transport_trial_test_counter(void);
extern uint32_t ahv_usb_transport_trial_test_frequency(void);
#define counter ahv_usb_transport_trial_test_counter
#define frequency ahv_usb_transport_trial_test_frequency
#else
static uint64_t counter(void)
{
    uint32_t lo,hi;__asm__ volatile("mrrc p15,0,%0,%1,c14":"=r"(lo),"=r"(hi));
    return ((uint64_t)hi<<32)|lo;
}
static uint32_t frequency(void)
{uint32_t v;__asm__ volatile("mrc p15,0,%0,c14,c0,0":"=r"(v));return v;}
#endif
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && AHV_USB_TRIAL_START_DELAY_SECONDS > 0
/* Waiting owns no transport/timer resources. The existing parent callback
 * admits the real start once; its deadline is measured, never a poll count. */
static unsigned delay_state;
static uint64_t delay_first,delay_last;
static AhvUsbPrint delay_logger;
static AhvUsbMapIO delay_map;
static AhvUsbMapDevice delay_device;
static AhvUsbPhyCableRead delay_cable;
static unsigned delay_load(void)
{return __atomic_load_n(&delay_state,__ATOMIC_ACQUIRE);}
static int delay_claim(unsigned from,unsigned to)
{return __atomic_compare_exchange_n(&delay_state,&from,to,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
static void delay_store(unsigned state)
{__atomic_store_n(&delay_state,state,__ATOMIC_RELEASE);}
static void delay_clear_arguments(void)
{delay_logger=0;delay_map=0;delay_device=0;delay_cable=0;}
static int trial_start_now(AhvUsbPrint logger,AhvUsbMapIO map,
                           AhvUsbMapDevice device,AhvUsbPhyCableRead cable)
#else
int ahv_hardware_trial_run(AhvUsbPrint logger,AhvUsbMapIO map,
                           AhvUsbMapDevice device,AhvUsbPhyCableRead cable)
#endif
{
    if(!logger || !map || !device || !cable || attempted)return AHV_USB_ARGUMENT;
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && AHV_USB_TRIAL_START_DELAY_SECONDS > 0
    if(frequency()!=24000000u) {finished=1;return AHV_USB_NOT_READY;}
    first=counter();
    if(first<delay_last) {finished=1;return AHV_USB_IO;}
    attempted=1;print=logger;
#else
    attempted=1;print=logger;
    if(frequency()!=24000000u) {finished=1;return AHV_USB_NOT_READY;}
    first=counter();
#endif
    int rc=ahv_usb_native_transport_start(logger,map,device,cable,
                                          AHV_USB_TRIAL_SYNTHETIC_SERIAL);
    const AhvUsbNativeTransportReport *r=ahv_usb_native_transport_report();
    print("AHV_USB_TRANSPORT_TRIAL_START rc=%d started=%u cable=%u/%u clock=%u phy=%u map=%u error=%d cleanup=%d watchdog=parent-owned\n",
          rc,r->started,r->cable_valid,r->cable_present,r->clock_claim,
          r->phy_claim,r->mapped,r->error,r->cleanup_error);
    const AhvUsbPhyNativeReport *phy=ahv_usb_phy_native_report();
    print("AHV_USB_TRANSPORT_TRIAL_PHY initial-valid=%x initial=%08x/%08x/%08x latest-valid=%x latest=%08x/%08x/%08x serial=%08x/%08x issued=%u pulse=%u/%u transaction=%u reset-required=%u power=%02x devctl=%02x hidden-readback=unavailable\n",
        phy->initial_valid,phy->initial[0],phy->initial[1],phy->initial[2],
        phy->latest_valid,phy->latest[0],phy->latest[1],phy->latest[2],
        r->serial_initial,r->serial_latest,r->serial_issued,
        r->serial_pulses_completed,r->serial_pulses_attempted,r->serial_transactions,
        r->serial_reset_required,r->controller_power,r->controller_devctl);
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
    if(!rc) {
        rc=ahv_usb_native_timer_start(logger,"7E18",AHV_USB_TIMER_KERNEL_SHA256);
        AhvUsbNativeTimerReport t={0};
        if(!rc)rc=ahv_usb_native_controller_serialized(timer_snapshot,&t);
        if(!rc && (!t.guards_valid || !t.owned || !t.attached || !t.armed ||
           !t.owner_retained || !t.loop_retained || t.stopping || t.error ||
           t.requested_interval_ms!=1))rc=AHV_USB_NOT_READY;
        if(!rc)timer_started=1;
        print("AHV_USB_TRANSPORT_TRIAL_TIMER_START rc=%d started=%u interval-request-ms=1 cadence=unmeasured\n",
              rc,timer_started);
        if(rc)(void)TRIAL_CLEANUP();
    }
#endif
    if(rc) {finished=1;TRACE_DUMP();}
    return rc;
}
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && AHV_USB_TRIAL_START_DELAY_SECONDS > 0
int ahv_hardware_trial_run(AhvUsbPrint logger,AhvUsbMapIO map,
                           AhvUsbMapDevice device,AhvUsbPhyCableRead cable)
{
    if(!logger || !map || !device || !cable || delay_load() || attempted)
        return AHV_USB_ARGUMENT;
    if(!delay_claim(0,3))return AHV_USB_ARGUMENT;
    print=logger;
    if(frequency()!=24000000u) {
        finished=1;delay_store(2);return AHV_USB_NOT_READY;
    }
    delay_first=delay_last=counter();
    delay_logger=logger;delay_map=map;delay_device=device;delay_cable=cable;
    print("AHV_USB_TRANSPORT_TRIAL_WAIT delay-seconds=%u deadline-seconds=80 hz=24000000 started=0 resources=0\n",
          (unsigned)AHV_USB_TRIAL_START_DELAY_SECONDS);
    delay_store(1);
    return 0;
}
#endif
int ahv_usb_transport_trial_poll(void)
{
#ifdef AHV_USB_KERNEL_DIAGNOSTIC_POLL
    /* Ordinary parent callback only. The observer owns cadence and its finite
     * budget; a finished transport still allows independent RAM observation. */
    ((void (*)(void))(uintptr_t)AHV_USB_KERNEL_DIAGNOSTIC_POLL)();
#endif
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && AHV_USB_TRIAL_START_DELAY_SECONDS > 0
    unsigned state=delay_load();
    if(state==3)return AHV_USB_BUSY;
    if(state==1) {
        uint64_t now=counter();int rc=0;
        if(frequency()!=24000000u)rc=AHV_USB_NOT_READY;
        else if(now<delay_first || now<delay_last)rc=AHV_USB_IO;
        else if(now-delay_first>=UINT64_C(24000000)*80u)rc=AHV_USB_TIMEOUT;
        if(rc) {
            if(!delay_claim(1,2))return AHV_USB_NOT_READY;
            finished=1;delay_clear_arguments();
            print("AHV_USB_TRANSPORT_TRIAL_WAIT_FAULT rc=%d started=0 resources=0\n",rc);
            return rc;
        }
        delay_last=now;
        if(now-delay_first<UINT64_C(24000000)*AHV_USB_TRIAL_START_DELAY_SECONDS)
            return AHV_USB_NOT_READY;
        if(!delay_claim(1,3))return AHV_USB_NOT_READY;
        AhvUsbPrint logger=delay_logger;AhvUsbMapIO map=delay_map;
        AhvUsbMapDevice device=delay_device;AhvUsbPhyCableRead cable=delay_cable;
        delay_clear_arguments();
        print("AHV_USB_TRANSPORT_TRIAL_WAIT_DONE elapsed-ticks=%08x/%08x started=0 resources=0\n",
              (uint32_t)((now-delay_first)>>32),(uint32_t)(now-delay_first));
        rc=trial_start_now(logger,map,device,cable);
        if(rc && !attempted)
            print("AHV_USB_TRANSPORT_TRIAL_WAIT_FAULT rc=%d started=0 resources=0\n",rc);
        delay_store(2);return rc;
    }
#endif
    if(!attempted || !print || finished)return AHV_USB_NOT_READY;
    uint64_t now=counter();
    if(now<first || now-first>=UINT64_C(24000000)*AHV_USB_TRIAL_ACTIVE_SECONDS) {
#if defined(AHV_USB_TRIAL_NATIVE_TIMER) && defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
        AhvUsbNativeTimerReport t={0};
        int snapshot_rc=timer_started?ahv_usb_native_controller_serialized(timer_snapshot,&t):AHV_USB_NOT_READY;
#endif
        finished=1;
        int rc=TRIAL_CLEANUP();
        print("AHV_USB_TRANSPORT_TRIAL_CUTOFF polls=%u cleanup=%d recovery=watchdog\n",polls,rc);
#if defined(AHV_USB_TRIAL_NATIVE_TIMER) && defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
        quiet_timer_report(&t,snapshot_rc);
#endif
        TRACE_DUMP();
        return AHV_USB_TIMEOUT;
    }
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
    AhvUsbNativeTimerReport t={0};
    int rc=timer_started?ahv_usb_native_controller_serialized(timer_snapshot,&t):AHV_USB_NOT_READY;
#if defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
    int snapshot_rc=rc;
#endif
    if(!rc && (t.error || t.stopping || !t.owned || !t.attached))
        rc=t.error?t.error:AHV_USB_NOT_READY;
#else
    int rc=ahv_usb_native_transport_poll();
#endif
    ++polls;
    const AhvUsbNativeTransportReport *r=ahv_usb_native_transport_report();
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
    const AhvUsbPublicationReport *p=ahv_usb_native_controller_report();
    if(r->pending_functions!=last_pending || r->connected!=last_connected ||
       r->resets!=last_reset || r->setups!=last_setup || !(polls%250u) ||
       (rc && rc!=AHV_USB_NOT_READY)) {
        print("AHV_USB_TRANSPORT_TRIAL_POLL n=%u rc=%d pending=%u descriptor=%u ready=%u cable=%u/%u connect=%u uncertain=%u reset=%u setup=%u in=%u out=%u reads=%u writes=%u error=%d clock=%d phy=%d cleanup=%d\n",
            polls,rc,r->pending_functions,p->descriptor_bytes,r->descriptors_ready,
            r->cable_valid,r->cable_present,r->connected,r->connection_uncertain,
            r->resets,r->setups,r->in_acks,r->out_packets,r->mmio_reads,r->mmio_writes,
            r->error,r->clock_error,r->phy_error,r->cleanup_error);
        last_pending=r->pending_functions;last_connected=r->connected;
        last_reset=r->resets;last_setup=r->setups;
    }
#endif
#ifdef AHV_USB_TRIAL_NATIVE_TIMER
#if !defined(AHV_USB_TRIAL_QUIET) || AHV_USB_TRIAL_QUIET != 1
    if(!(polls%250u) || rc)print("AHV_USB_TRANSPORT_TRIAL_TIMER callbacks=%u polls=%u intervals=%u lt500us=%u lt1ms=%u lt2ms=%u lt5ms=%u ge5ms=%u max-interval-ns=%08x/%08x max-poll-ns=%08x/%08x error=%d\n",
        t.callbacks,t.polls,t.interval_samples,t.below_half_ms,t.below_one_ms,
        t.below_two_ms,t.below_five_ms,t.five_ms_or_more,
        (uint32_t)(t.max_interval_ns>>32),(uint32_t)t.max_interval_ns,
        (uint32_t)(t.max_callback_ns>>32),(uint32_t)t.max_callback_ns,t.error);
#endif
    if(rc || r->stopping || r->error || r->connection_uncertain) {
        finished=1;int stopped=TRIAL_CLEANUP();
        print("AHV_USB_TRANSPORT_TRIAL_TIMER_FAULT rc=%d cleanup=%d recovery=watchdog\n",rc,stopped);
#if defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
        quiet_timer_report(&t,snapshot_rc);
#endif
        TRACE_DUMP();
    }
#else
    if(rc && rc!=AHV_USB_NOT_READY) {finished=1;TRACE_DUMP();}
#endif
    return rc;
}
int ahv_hardware_trial_cleanup(void)
{
#if defined(AHV_USB_TRIAL_START_DELAY_SECONDS) && AHV_USB_TRIAL_START_DELAY_SECONDS > 0
    if(delay_load()==3)return AHV_USB_BUSY;
    if(delay_claim(1,2)) {
        finished=1;delay_clear_arguments();
        print("AHV_USB_TRANSPORT_TRIAL_WAIT_CANCEL started=0 resources=0\n");
        return 0;
    }
    if(delay_load()==3)return AHV_USB_BUSY;
#endif
    if(!attempted)return 0;
    finished=1;
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    int rc=TRIAL_CLEANUP();TRACE_DUMP();return rc;
#else
    return TRIAL_CLEANUP();
#endif
}
