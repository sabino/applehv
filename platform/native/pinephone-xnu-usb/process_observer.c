/* SPDX-License-Identifier: MIT */
/* Original prospective diagnostic. observer_abi.h is generated from guarded
 * exact-build bindings. Its callbacks borrow proc only within the caller's
 * lifetime, retain no references and preserve every original call/result. */
#include "process_observer.h"
#include "observer_abi.h"
#ifndef AHV_OBSERVER_START_FLAGS
#define AHV_OBSERVER_START_FLAGS 0u
#endif

static AhvProcessObserverEvent events[AHV_PROCESS_OBSERVER_CAPACITY];
static unsigned published[AHV_PROCESS_OBSERVER_CAPACITY];
static unsigned writer,count,attempted,overflow,contention_dropped;

static int claim(void)
{
    unsigned idle=0;
    return __atomic_compare_exchange_n(&writer,&idle,1u,0,
        __ATOMIC_ACQUIRE,__ATOMIC_RELAXED);
}
static void release(void) { __atomic_store_n(&writer,0u,__ATOMIC_RELEASE); }
static void copy_bytes(void *output,const void *input,unsigned bytes)
{
    unsigned char *out=output;
    const volatile unsigned char *in=input;
    for(unsigned i=0;i<bytes;++i)out[i]=in[i];
}
static void zero_bytes(void *output,unsigned bytes)
{
    volatile unsigned char *out=output;
    for(unsigned i=0;i<bytes;++i)out[i]=0;
}
#if defined(AHV_OBSERVER_ACTIVATION_CALLER_GUARD) && AHV_OBSERVER_ACTIVATION_CALLER_GUARD
static AhvProcessObserverQuery queries[AHV_PROCESS_QUERY_CAPACITY];
static unsigned query_published[AHV_PROCESS_QUERY_CAPACITY];
static unsigned query_count,query_attempted,query_overflow,query_contention;
static int query_name(void *process)
{
    if(!process)return 0;
    const char *name=AHV_OBSERVER_READ_NAME(process);
    static const char expected[]="lockdownd";
    if(!name)return 0;
    for(unsigned i=0;i<sizeof(expected);++i)if(name[i]!=expected[i])return 0;
    return 1;
}
static int user_words(uint32_t address)
{
    return address>=0x1000u && address<=0xbffffff8u && !(address&3u);
}
static void query_caller(AhvProcessObserverQuery *query)
{
    query->reason=AHV_QUERY_KERNEL_CONTEXT;
    /* copyin is allowed to fault/sleep: never mask IRQs or acquire our
     * publication lock around these current-owned stack reads. */
    uint32_t kernel_cpsr=AHV_OBSERVER_KERNEL_CPSR();
    if((kernel_cpsr&0x29fu)!=0x13u)return; /* SVC, IRQ enabled, little endian. */
    query->reason=AHV_QUERY_CURRENT_THREAD;
    void *thread=AHV_OBSERVER_CURRENT_THREAD();
    uintptr_t address=(uintptr_t)thread;
    if(!thread || (address&3u) || address>UINTPTR_MAX-0x328u)return;
#if defined(__arm__)
    if(address<0xc0000000u)return;
#endif
    /* Exact get_user_regs panics on a foreign UPCB. Admit its invariant first;
     * this current thread owns the saved syscall state for the whole call. */
    if(AHV_OBSERVER_THREAD_UPCB(thread)!=(uintptr_t)thread+0x1ccu)return;
    const volatile uint32_t *regs=AHV_OBSERVER_GET_USER_REGS(thread);
    if((uintptr_t)regs!=(uintptr_t)thread+0x1ccu)return;
    query->reason=AHV_QUERY_USER_STATE;
    query->r7=regs[7];query->r12=regs[12];query->sp=regs[13];
    query->lr=regs[14];query->pc=regs[15];query->cpsr=regs[16];
    if((query->cpsr&0x23fu)!=0x10u)return; /* ARM, user, little endian. */
    query->reason=AHV_QUERY_SYSCALL_CONTEXT;
    if(query->pc!=0x33aaf02cu || query->lr!=0x33ab6989u || query->r12!=202u)return;
    query->reason=AHV_QUERY_FRAME_RANGE;
    if(!user_words(query->sp) || !user_words(query->r7) ||
       query->r7<query->sp || query->r7-query->sp!=0x14u ||
       query->r7>0xbfffff94u)return;
    uint32_t frame[2];
    query->reason=AHV_QUERY_FRAME0_COPY;
    query->copyin_error=AHV_OBSERVER_COPYIN(query->r7,frame,sizeof(frame));
    if(query->copyin_error)return;
    query->frame1=frame[0];query->sysctlbyname_return=frame[1];
    query->reason=AHV_QUERY_FRAME_CHAIN;
    if(query->sysctlbyname_return!=0x33adf6d5u || !user_words(query->frame1) ||
       query->frame1!=query->r7+0x64u)return;
    query->reason=AHV_QUERY_FRAME1_COPY;
    query->copyin_error=AHV_OBSERVER_COPYIN(query->frame1,frame,sizeof(frame));
    if(query->copyin_error)return;
    query->caller_pc=frame[1];query->reason=AHV_QUERY_OTHER_CALLER;
    if(query->caller_pc==0x95f8u) {
        query->reason=AHV_QUERY_ACTIVATION;query->activation_selected=1u;
    }
}
static void query_publish(AhvProcessObserverQuery *query)
{
    if(!claim()) { __atomic_fetch_add(&query_contention,1u,__ATOMIC_RELAXED);return; }
    query->sequence=++query_attempted;
    unsigned slot=query_count;
    if(slot==AHV_PROCESS_QUERY_CAPACITY) { ++query_overflow;release();return; }
    copy_bytes(&queries[slot],query,sizeof(*query));
#ifdef AHV_PROCESS_OBSERVER_TEST
    ahv_observer_test_query_before_publish(slot);
#endif
    __atomic_store_n(&query_published[slot],1u,__ATOMIC_RELEASE);
    __atomic_store_n(&query_count,slot+1u,__ATOMIC_RELEASE);release();
}
int ahv_observer_copy_query(uint32_t index,AhvProcessObserverQuery *output)
{
    if(!output || index>=__atomic_load_n(&query_count,__ATOMIC_ACQUIRE) ||
       index>=AHV_PROCESS_QUERY_CAPACITY ||
       !__atomic_load_n(&query_published[index],__ATOMIC_ACQUIRE))return -1;
    copy_bytes(output,&queries[index],sizeof(*output));return 0;
}
int ahv_observer_query_snapshot(AhvProcessObserverQuerySnapshot *output)
{
    if(!output)return -1;
    if(!claim())return -2;
    AhvProcessObserverQuerySnapshot snapshot;zero_bytes(&snapshot,sizeof(snapshot));
    snapshot.abi_version=AHV_PROCESS_QUERY_ABI;snapshot.record_bytes=sizeof(AhvProcessObserverQuery);
    snapshot.capacity=AHV_PROCESS_QUERY_CAPACITY;snapshot.count=query_count;
    snapshot.attempted=query_attempted;snapshot.overflow=query_overflow;
    snapshot.contention_dropped=__atomic_load_n(&query_contention,__ATOMIC_ACQUIRE);
    snapshot.max_retained_sequence=query_count?queries[query_count-1u].sequence:0;
    snapshot.sampled_tick=AHV_OBSERVER_TICK();release();
    copy_bytes(output,&snapshot,sizeof(snapshot));return 0;
}
void ahv_observer_dump_queries_until(void (*log)(const char *,...),uint32_t max_queries)
{
    if(!log)return;
    AhvProcessObserverQuerySnapshot snapshot;
    int result=ahv_observer_query_snapshot(&snapshot);
    if(result) { log("AHV_USB_PROCESS_QUERY_UNAVAILABLE rc=%d\n",result);return; }
    unsigned limit=snapshot.count<max_queries?snapshot.count:max_queries;
    log("AHV_USB_PROCESS_QUERY_BEGIN abi=%u record=%u capacity=%u count=%u limit=%u immutable-prefix=1\n",
        snapshot.abi_version,snapshot.record_bytes,snapshot.capacity,snapshot.count,limit);
    unsigned copied=0;
    for(unsigned i=0;i<limit;++i) {
        AhvProcessObserverQuery query;if(ahv_observer_copy_query(i,&query))break;
        log("AHV_USB_PROCESS_QUERY_EVENT sequence=%u pid=%u version=%u tick=%08x/%08x reason=%u pc=%08x lr=%08x cpsr=%08x sp=%08x r7=%08x frame1=%08x sysctl_return=%08x caller_pc=%08x r12=%u copyin=%d activation=%u result=%d\n",
            query.sequence,query.pid,query.version,(uint32_t)(query.tick>>32),(uint32_t)query.tick,
            query.reason,query.pc,query.lr,query.cpsr,query.sp,query.r7,query.frame1,
            query.sysctlbyname_return,query.caller_pc,query.r12,query.copyin_error,
            query.activation_selected,query.result);++copied;
    }
    log("AHV_USB_PROCESS_QUERY_SUMMARY sampled-at=dump tick=%08x/%08x attempted=%u overflow=%u contention=%u max_retained_sequence=%u\n",
        (uint32_t)(snapshot.sampled_tick>>32),(uint32_t)snapshot.sampled_tick,snapshot.attempted,
        snapshot.overflow,snapshot.contention_dropped,snapshot.max_retained_sequence);
    log("AHV_USB_PROCESS_QUERY_END count=%u limit=%u copied=%u\n",snapshot.count,limit,copied);
}
#endif
static void observe(void *process,unsigned kind,int result,uint32_t status)
{
    if(!process)return;
    const char *name=AHV_OBSERVER_READ_NAME(process);
    if(!name)return;
    AhvProcessObserverEvent event;
    zero_bytes(&event,sizeof(event));
    static const char expected[]="lockdownd";
    /* Read each relevant name byte once, bounded by the exact expected name.
     * Current syscall/exec/exit ownership supplies the borrowed lifetime. */
    for(unsigned i=0;i<sizeof(expected);++i) {
        char value=name[i];
        if(value!=expected[i])return;
        event.name[i]=value;
    }
    event.kind=kind;event.pid=AHV_OBSERVER_READ_PID(process);
    event.version=AHV_OBSERVER_READ_VERSION(process);
    event.tick=AHV_OBSERVER_TICK();event.result=result;event.raw_status=status;
    if(!claim()) {
        __atomic_fetch_add(&contention_dropped,1u,__ATOMIC_RELAXED);return;
    }
    event.sequence=++attempted;
    unsigned slot=count;
    if(slot==AHV_PROCESS_OBSERVER_CAPACITY) { ++overflow;release();return; }
    copy_bytes(&events[slot],&event,sizeof(event));
#ifdef AHV_PROCESS_OBSERVER_TEST
    ahv_observer_test_before_publish(slot);
#endif
    __atomic_store_n(&published[slot],1u,__ATOMIC_RELEASE);
    __atomic_store_n(&count,slot+1u,__ATOMIC_RELEASE);
    release();
}
int ahv_observer_copy_event(uint32_t index,AhvProcessObserverEvent *output)
{
    if(!output || index>=__atomic_load_n(&count,__ATOMIC_ACQUIRE) ||
       index>=AHV_PROCESS_OBSERVER_CAPACITY ||
       !__atomic_load_n(&published[index],__ATOMIC_ACQUIRE))return -1;
    copy_bytes(output,&events[index],sizeof(*output));return 0;
}
static int is_exec(const AhvProcessObserverEvent *event)
{
    return event->kind==AHV_OBSERVER_EXEC_RETURN ||
        event->kind==AHV_OBSERVER_IMAGE_SUCCESS;
}
static unsigned instances(unsigned length,int scoped)
{
    unsigned total=0;
    for(unsigned i=0;i<length;++i) {
        const AhvProcessObserverEvent *event=&events[i];
        if(scoped?event->kind!=AHV_OBSERVER_HW_MACHINE_RESULT:!is_exec(event))continue;
        unsigned j=0;
        for(;j<i;++j) {
            const AhvProcessObserverEvent *prior=&events[j];
            if((scoped?prior->kind==AHV_OBSERVER_HW_MACHINE_RESULT:is_exec(prior)) &&
               prior->pid==event->pid && prior->version==event->version)break;
        }
        if(j==i)++total;
    }
    return total;
}
int ahv_observer_snapshot(AhvProcessObserverSnapshot *output)
{
    if(!output)return -1;
    if(!claim())return -2;
    AhvProcessObserverSnapshot snapshot;
    zero_bytes(&snapshot,sizeof(snapshot));
    snapshot.abi_version=AHV_PROCESS_OBSERVER_ABI;snapshot.bytes=sizeof(snapshot);
    snapshot.event_bytes=sizeof(AhvProcessObserverEvent);
    snapshot.capacity=AHV_PROCESS_OBSERVER_CAPACITY;
    snapshot.start_flags=AHV_OBSERVER_START_FLAGS;snapshot.count=count;
    snapshot.attempted=attempted;snapshot.overflow=overflow;
    snapshot.exec_instances=instances(count,0);snapshot.scoped_instances=instances(count,1);
    snapshot.exec_restarts_lower_bound=snapshot.exec_instances?snapshot.exec_instances-1u:0;
    snapshot.contention_dropped=__atomic_load_n(&contention_dropped,__ATOMIC_ACQUIRE);
    snapshot.coverage_qualified=(snapshot.start_flags&AHV_OBSERVER_START_BOOT_HOOKS_VERIFIED) &&
        !snapshot.overflow && !snapshot.contention_dropped;
    snapshot.max_retained_sequence=count?events[count-1u].sequence:0;
    /* Generated production TICK is a pure architectural counter read. */
    snapshot.sampled_tick=AHV_OBSERVER_TICK();
    release();copy_bytes(output,&snapshot,sizeof(snapshot));return 0;
}
int ahv_observer_exec_wrapper(void *process,void *args,void *retval)
{
    int result=AHV_OBSERVER_CALL_EXEC(process,args,retval);
    if(result==0 || result==-2)observe(process,AHV_OBSERVER_EXEC_RETURN,result,0);
    return result;
}
int ahv_observer_image_wrapper(void *image)
{
    void *child;
#if defined(__arm__)
    /* Exact 7E18 callsite carries its borrowed child in callee-saved r8.
     * Host fixture injection is not evidence for this register contract. */
    __asm__ volatile("mov %0, r8" : "=r"(child));
#else
    child=AHV_OBSERVER_IMAGE_CHILD();
#endif
    int result=AHV_OBSERVER_CALL_IMAGE(image);
    if(!result)observe(child,AHV_OBSERVER_IMAGE_SUCCESS,result,0);
    return result;
}
int ahv_observer_hw_machine_wrapper(void *oid,void *arg1,int arg2,void *request)
{
#if defined(AHV_OBSERVER_ACTIVATION_CALLER_GUARD) && AHV_OBSERVER_ACTIVATION_CALLER_GUARD
    void *process=AHV_OBSERVER_CURRENT_PROCESS();
    int target=(uintptr_t)oid==AHV_OBSERVER_HW_MACHINE_OID && arg2==1 && query_name(process);
    AhvProcessObserverQuery query;
    if(target) {
        zero_bytes(&query,sizeof(query));query.pid=AHV_OBSERVER_READ_PID(process);
        query.version=AHV_OBSERVER_READ_VERSION(process);query.tick=AHV_OBSERVER_TICK();
        query_caller(&query);
#if defined(AHV_OBSERVER_DIAGNOSTIC_QUERY)
        /* Optional exact-build sampler owns any references it acquires.
         * This callback is outside our publication lock and preserves the
         * syscall/result. Absent by default, including production builds. */
        AHV_OBSERVER_DIAGNOSTIC_QUERY(&query,AHV_OBSERVER_CURRENT_THREAD());
#endif
    }
    int result=target && query.activation_selected?
        AHV_OBSERVER_CALL_HW_MACHINE(oid,arg1,arg2,request):
        AHV_OBSERVER_STOCK_HW_MACHINE(oid,arg1,arg2,request);
    if(target) {
        query.result=result;query_publish(&query);
        observe(process,AHV_OBSERVER_HW_MACHINE_RESULT,result,0);
    }
#else
    int result=AHV_OBSERVER_CALL_HW_MACHINE(oid,arg1,arg2,request);
    if((uintptr_t)oid==AHV_OBSERVER_HW_MACHINE_OID && arg2==1)
        observe(AHV_OBSERVER_CURRENT_PROCESS(),AHV_OBSERVER_HW_MACHINE_RESULT,result,0);
#endif
    return result;
}
void ahv_observer_exit_prepare_normal(void *process,uint32_t status)
{
    observe(process,AHV_OBSERVER_EXIT_NORMAL,0,status);
    AHV_OBSERVER_CALL_PREPARE_EXIT(process,status);
}
void ahv_observer_exit_prepare_fallback(void *process,uint32_t status)
{
    observe(process,AHV_OBSERVER_EXIT_FALLBACK,0,status);
    AHV_OBSERVER_CALL_PREPARE_EXIT(process,status);
}
void ahv_observer_dump_until(void (*log)(const char *,...),uint32_t max_events)
{
    if(!log)return;
    AhvProcessObserverSnapshot snapshot;
    int result=ahv_observer_snapshot(&snapshot);
    if(result) { log("AHV_USB_PROCESS_HISTORY_UNAVAILABLE rc=%d\n",result);return; }
    unsigned limit=snapshot.count<max_events?snapshot.count:max_events;
    log("AHV_USB_PROCESS_HISTORY_BEGIN abi=%u record=%u capacity=%u count=%u limit=%u start_flags=%u immutable-prefix=1\n",
        snapshot.abi_version,snapshot.event_bytes,snapshot.capacity,snapshot.count,limit,snapshot.start_flags);
    unsigned copied=0;
    for(unsigned i=0;i<limit;++i) {
        AhvProcessObserverEvent event;
        if(ahv_observer_copy_event(i,&event))break;
        log("AHV_USB_PROCESS_HISTORY_EVENT sequence=%u kind=%u pid=%u version=%u tick=%08x/%08x result=%d raw_status=%08x name=%s\n",
            event.sequence,event.kind,event.pid,event.version,(uint32_t)(event.tick>>32),
            (uint32_t)event.tick,event.result,event.raw_status,event.name);
        ++copied;
    }
    log("AHV_USB_PROCESS_HISTORY_SUMMARY sampled-at=dump tick=%08x/%08x max_retained_sequence=%u attempted=%u overflow=%u contention=%u exec_instances=%u scoped_instances=%u exec_restarts_lower_bound=%u coverage_qualified=%u prior-history=unobserved vfork-and-reap=unobserved\n",
        (uint32_t)(snapshot.sampled_tick>>32),(uint32_t)snapshot.sampled_tick,snapshot.max_retained_sequence,
        snapshot.attempted,snapshot.overflow,snapshot.contention_dropped,snapshot.exec_instances,
        snapshot.scoped_instances,snapshot.exec_restarts_lower_bound,snapshot.coverage_qualified);
    log("AHV_USB_PROCESS_HISTORY_END count=%u limit=%u copied=%u\n",snapshot.count,limit,copied);
}
void ahv_observer_dump(void (*log)(const char *,...))
{
    ahv_observer_dump_until(log,AHV_PROCESS_OBSERVER_CAPACITY);
}
