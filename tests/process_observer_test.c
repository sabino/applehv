/* SPDX-License-Identifier: MIT */
/* Actual original wrappers with synthetic callees and borrowed proc values. */
#include "process_observer.h"
#include "observer_abi.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t pid,version;const char *name; } Process;
static Process process={18,7,"lockdownd"},other={19,8,"SpringBoard"};
static void *arguments=(void *)0x1234,*return_values=(void *)0x5678;
static void *image=(void *)0x9876,*current=&process;
static int exec_result,image_result,hw_result,prepared;
static unsigned exec_calls,image_calls,hw_calls,prepare_calls;
static uint64_t ticks=UINT64_C(0x1234567800000000);
static unsigned reenter,inside_reentry,log_events,log_begin,log_summary,log_end;
static unsigned mutate_on_exec;
#if defined(AHV_OBSERVER_ACTIVATION_CALLER_GUARD) && AHV_OBSERVER_ACTIVATION_CALLER_GUARD
static AhvProcessObserverEvent event(unsigned index);
static union { uint64_t align; unsigned char bytes[0x400]; } thread_storage;
static uint32_t kernel_cpsr=0x13u,frame0=0x70001000u,frame1=0x70001064u;
static uint32_t frame0_return=0x33adf6d5u,caller_return=0x95f8u;
static unsigned stock_calls,copy_calls,regs_calls,thread_missing,thread_unaligned,thread_overflow;
static unsigned upcb_wrong,regs_wrong;
static unsigned copy_fail,query_reenter,query_inside,query_log_events;
static int stock_result=-37;
uint32_t fake_kernel_cpsr(void) { return kernel_cpsr; }
void *fake_thread(void)
{
    if(thread_missing)return 0;
    if(thread_overflow)return (void *)(UINTPTR_MAX-3u);
    return thread_storage.bytes+thread_unaligned;
}
uintptr_t fake_upcb(void *thread) { return (uintptr_t)thread+0x1ccu+4u*upcb_wrong; }
const volatile uint32_t *fake_regs(void *thread)
{
    ++regs_calls;return (const volatile uint32_t *)((unsigned char *)thread+0x1ccu+4u*regs_wrong);
}
int fake_copyin(uint32_t address,void *out,unsigned bytes)
{
    assert(bytes==8 && ++copy_calls<=2u);
    if(copy_fail==copy_calls)return copy_calls==1?14:5;
    uint32_t pair[2];
    if(copy_calls==1) { assert(address==frame0);pair[0]=frame1;pair[1]=frame0_return; }
    else { assert(address==frame1);pair[0]=0x70002000u;pair[1]=caller_return; }
    memcpy(out,pair,8);return 0;
}
int fake_stock_hw(void *oid,void *arg1,int arg2,void *request)
{
    assert(arg1==arguments && request==return_values);
    assert(oid==(void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID || oid==(void *)0x1111);
    assert(arg2==1 || arg2==2);++stock_calls;return stock_result;
}
static uint32_t *user_regs(void) { return (uint32_t *)(thread_storage.bytes+0x1ccu); }
static void reset_frame(void)
{
    memset(thread_storage.bytes,0,sizeof(thread_storage.bytes));
    uint32_t *r=user_regs();r[7]=frame0;r[12]=202;r[13]=frame0-0x14;
    r[14]=0x33ab6989u;r[15]=0x33aaf02cu;r[16]=0x10u;
    copy_calls=regs_calls=0;
}
static AhvProcessObserverQuerySnapshot query_snapshot(void)
{
    AhvProcessObserverQuerySnapshot out;assert(!ahv_observer_query_snapshot(&out));
    assert(out.record_bytes==72 && out.capacity==64 && out.abi_version==1);
    assert(out.count<=64 && out.attempted==out.count+out.overflow);return out;
}
static AhvProcessObserverQuery query_row(unsigned n)
{
    AhvProcessObserverQuery out;assert(!ahv_observer_copy_query(n,&out));
    assert(out.sequence==n+1);return out;
}
static int guarded_query(void)
{
    return ahv_observer_hw_machine_wrapper((void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID,
        arguments,1,return_values);
}
void ahv_observer_test_query_before_publish(unsigned slot)
{
    if(!query_reenter || query_inside)return;
    query_inside=1;
    AhvProcessObserverQuery q,before;memset(&q,0x5a,sizeof(q));before=q;
    assert(ahv_observer_copy_query(slot,&q)==-1 && !memcmp(&q,&before,sizeof(q)));
    AhvProcessObserverQuerySnapshot s,previous;memset(&s,0xa5,sizeof(s));previous=s;
    assert(ahv_observer_query_snapshot(&s)==-2 && !memcmp(&s,&previous,sizeof(s)));
    copy_calls=0;assert(guarded_query()==hw_result);query_inside=0;
}
static void query_log(const char *format,...)
{
    char text[768];va_list args;va_start(args,format);int n=vsnprintf(text,sizeof(text),format,args);
    va_end(args);assert(n>0 && (unsigned)n<sizeof(text));
    if(strstr(text,"QUERY_EVENT")) {
        ++query_log_events;assert(strstr(text,"caller_pc=000095f8"));
    }
    if(strstr(text,"QUERY_BEGIN") && !query_inside) {
        query_inside=1;copy_calls=0;assert(guarded_query()==hw_result);query_inside=0;
    }
}
static void guard_scenario(const char *scenario)
{
    assert(sizeof(AhvProcessObserverQuery)==72 && sizeof(AhvProcessObserverQuerySnapshot)==40);
    reset_frame();hw_result=11;
    unsigned expected_reason=AHV_QUERY_ACTIVATION,expected_copy=2;
    if(!strcmp(scenario,"guard-positive")) { }
    else if(!strcmp(scenario,"guard-product")) { caller_return=0xb448u;expected_reason=AHV_QUERY_OTHER_CALLER; }
    else if(!strcmp(scenario,"guard-caller")) { caller_return=0x95fcu;expected_reason=AHV_QUERY_OTHER_CALLER; }
    else if(!strcmp(scenario,"guard-pc")) { user_regs()[15]++;expected_reason=AHV_QUERY_SYSCALL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-lr")) { user_regs()[14]&=~1u;expected_reason=AHV_QUERY_SYSCALL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-number")) { user_regs()[12]=201;expected_reason=AHV_QUERY_SYSCALL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-mode")) { user_regs()[16]=0x13;expected_reason=AHV_QUERY_USER_STATE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-thumb")) { user_regs()[16]|=0x20;expected_reason=AHV_QUERY_USER_STATE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-endian")) { user_regs()[16]|=0x200;expected_reason=AHV_QUERY_USER_STATE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-irq")) { kernel_cpsr|=0x80;expected_reason=AHV_QUERY_KERNEL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-kmode")) { kernel_cpsr=0x12;expected_reason=AHV_QUERY_KERNEL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-kendian")) { kernel_cpsr|=0x200;expected_reason=AHV_QUERY_KERNEL_CONTEXT;expected_copy=0; }
    else if(!strcmp(scenario,"guard-thread")) { thread_missing=1;expected_reason=AHV_QUERY_CURRENT_THREAD;expected_copy=0; }
    else if(!strcmp(scenario,"guard-thread-align")) { thread_unaligned=1;expected_reason=AHV_QUERY_CURRENT_THREAD;expected_copy=0; }
    else if(!strcmp(scenario,"guard-thread-wrap")) { thread_overflow=1;expected_reason=AHV_QUERY_CURRENT_THREAD;expected_copy=0; }
    else if(!strcmp(scenario,"guard-upcb")) { upcb_wrong=1;expected_reason=AHV_QUERY_CURRENT_THREAD;expected_copy=0; }
    else if(!strcmp(scenario,"guard-regs")) { regs_wrong=1;expected_reason=AHV_QUERY_CURRENT_THREAD;expected_copy=0; }
    else if(!strcmp(scenario,"guard-align")) { user_regs()[7]++;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-low")) { user_regs()[7]=0xffc;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-high")) { user_regs()[7]=0xbfffff98;user_regs()[13]=0xbfffff84;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-wrap")) { user_regs()[7]=0xfffffffcu;user_regs()[13]=0xffffffe8;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-sp")) { user_regs()[13]+=4;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-sp-reverse")) { user_regs()[13]=frame0+4;expected_reason=AHV_QUERY_FRAME_RANGE;expected_copy=0; }
    else if(!strcmp(scenario,"guard-chain")) { frame1+=4;expected_reason=AHV_QUERY_FRAME_CHAIN;expected_copy=1; }
    else if(!strcmp(scenario,"guard-chain-return")) { frame0_return=0x33adf6bbu;expected_reason=AHV_QUERY_FRAME_CHAIN;expected_copy=1; }
    else if(!strcmp(scenario,"guard-frame1-high")) { frame1=0xc0000000u;expected_reason=AHV_QUERY_FRAME_CHAIN;expected_copy=1; }
    else if(!strcmp(scenario,"guard-copy0")) { copy_fail=1;expected_reason=AHV_QUERY_FRAME0_COPY;expected_copy=1; }
    else if(!strcmp(scenario,"guard-copy1")) { copy_fail=2;expected_reason=AHV_QUERY_FRAME1_COPY;expected_copy=2; }
    else if(!strcmp(scenario,"guard-names")) {
        const char *names[]={"lockdown","lockdowndX","Lockdownd","SpringBoard","",0};
        for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i) {
            process.name=names[i];assert(guarded_query()==stock_result);
        }
        current=0;assert(guarded_query()==stock_result);
        assert(stock_calls==7 && !hw_calls && !copy_calls && !query_snapshot().count);return;
    } else if(!strcmp(scenario,"guard-oid")) {
        assert(ahv_observer_hw_machine_wrapper((void *)0x1111,arguments,1,return_values)==stock_result);
        assert(ahv_observer_hw_machine_wrapper((void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID,
            arguments,2,return_values)==stock_result);
        assert(stock_calls==2 && !hw_calls && !copy_calls && !query_snapshot().count);return;
    } else if(!strcmp(scenario,"guard-cap")) {
        for(unsigned i=0;i<70;++i) { process.version=i;copy_calls=0;assert(guarded_query()==hw_result); }
        AhvProcessObserverQuerySnapshot s=query_snapshot();assert(s.count==64 && s.overflow==6 && s.attempted==70);
        for(unsigned i=0;i<64;++i)assert(query_row(i).version==i);
        AhvProcessObserverQuery q,before;memset(&q,0x33,sizeof(q));before=q;
        assert(ahv_observer_copy_query(64,&q)==-1 && !memcmp(&q,&before,sizeof(q)));return;
    } else if(!strcmp(scenario,"guard-nested")) {
        query_reenter=1;assert(guarded_query()==hw_result);
        assert(query_snapshot().count==1 && query_snapshot().contention_dropped==1 && hw_calls==2);return;
    } else if(!strcmp(scenario,"guard-dump")) {
        assert(guarded_query()==hw_result);AhvProcessObserverQuerySnapshot at_syn=query_snapshot();
        copy_calls=0;assert(guarded_query()==hw_result);
        ahv_observer_dump_queries_until(query_log,at_syn.count);
        assert(query_log_events==1 && query_snapshot().count==3 && at_syn.count==1);
        unsigned count=query_snapshot().count;ahv_observer_dump_queries_until(0,64);
        assert(query_snapshot().count==count);return;
    } else if(!strcmp(scenario,"guard-outputs")) {
        assert(ahv_observer_query_snapshot(0)==-1 && ahv_observer_copy_query(0,0)==-1);
        AhvProcessObserverQuery q,before;memset(&q,0x44,sizeof(q));before=q;
        assert(ahv_observer_copy_query(0,&q)==-1 && !memcmp(&q,&before,sizeof(q)));return;
    } else assert(0);
    int selected=expected_reason==AHV_QUERY_ACTIVATION;
    assert(guarded_query()==(selected?hw_result:stock_result));
    assert(copy_calls==expected_copy && hw_calls==(unsigned)selected && stock_calls==(unsigned)!selected);
    if(upcb_wrong)assert(!regs_calls);
    AhvProcessObserverQuery q=query_row(0);
    assert(q.reason==expected_reason && q.activation_selected==(unsigned)selected);
    assert(q.result==(selected?hw_result:stock_result) && q.pid==18 && q.version==7);
    assert(q.copyin_error==(copy_fail==1?14:copy_fail==2?5:0));
    assert(q.tick==UINT64_C(0x1234567800000000));
    assert(event(0).kind==AHV_OBSERVER_HW_MACHINE_RESULT && event(0).result==q.result);
}
#endif

int fake_exec(void *p,void *args,void *retval)
{
    assert(p==&process && args==arguments && retval==return_values);++exec_calls;
    if(mutate_on_exec)process.name="lockdownd";
    return exec_result;
}
int fake_image(void *value) { assert(value==image);++image_calls;return image_result; }
int fake_hw(void *oid,void *arg1,int arg2,void *request)
{
    assert(arg1==arguments && request==return_values);
    assert(oid==(void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID || oid==(void *)0x1111);
    assert(arg2==1 || arg2==2);++hw_calls;return hw_result;
}
void fake_prepare(void *p,uint32_t status)
{
    assert(p==&process);++prepare_calls;prepared=(int)status;
    /* Row is published before forwarding, and proc is not retained later. */
    AhvProcessObserverSnapshot snapshot;assert(!ahv_observer_snapshot(&snapshot));
    if(!strcmp(process.name,"lockdownd")) {
        AhvProcessObserverEvent event;
        assert(!ahv_observer_copy_event(snapshot.count-1u,&event));
        assert(event.raw_status==status && event.pid==process.pid);
    }
    process.name="gone";
}
void *fake_current(void) { return current; }
uint32_t fake_pid(void *p) { return ((Process *)p)->pid; }
uint32_t fake_version(void *p) { return ((Process *)p)->version; }
const char *fake_name(void *p) { return ((Process *)p)->name; }
uint64_t fake_tick(void) { return ticks++; }
void *fake_child(void) { return current; }
void ahv_observer_test_before_publish(unsigned slot)
{
    if(!reenter || inside_reentry)return;
    inside_reentry=1;
    AhvProcessObserverEvent event,unchanged;memset(&event,0xa5,sizeof(event));unchanged=event;
    assert(ahv_observer_copy_event(slot,&event)==-1);
    assert(!memcmp(&event,&unchanged,sizeof(event)));
    AhvProcessObserverSnapshot snapshot,before;memset(&snapshot,0x5a,sizeof(snapshot));before=snapshot;
    assert(ahv_observer_snapshot(&snapshot)==-2);
    assert(!memcmp(&snapshot,&before,sizeof(snapshot)));
    assert(ahv_observer_hw_machine_wrapper((void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID,
        arguments,1,return_values)==hw_result);
    inside_reentry=0;
}
static AhvProcessObserverSnapshot snapshot(void)
{
    AhvProcessObserverSnapshot result;assert(!ahv_observer_snapshot(&result));
    assert(result.abi_version==1 && result.bytes==sizeof(result));
    assert(result.event_bytes==sizeof(AhvProcessObserverEvent));
    assert(result.capacity==64 && result.count<=64);
    assert(result.attempted==result.count+result.overflow);
    return result;
}
static AhvProcessObserverEvent event(unsigned index)
{
    AhvProcessObserverEvent result;assert(!ahv_observer_copy_event(index,&result));
    assert(result.sequence==index+1 && !strcmp(result.name,"lockdownd"));
    return result;
}
static void exec(void)
{
    assert(ahv_observer_exec_wrapper(&process,arguments,return_values)==exec_result);
}
static void query(void)
{
    assert(ahv_observer_hw_machine_wrapper((void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID,
        arguments,1,return_values)==hw_result);
}
static void log_output(const char *format,...)
{
    char text[768];va_list args;va_start(args,format);int n=vsnprintf(text,sizeof(text),format,args);
    va_end(args);assert(n>0 && (unsigned)n<sizeof(text));
    if(strstr(text,"HISTORY_BEGIN"))++log_begin;
    else if(strstr(text,"HISTORY_EVENT")) { ++log_events;assert(strstr(text,"name=lockdownd")); }
    else if(strstr(text,"HISTORY_SUMMARY")) {
        ++log_summary;assert(strstr(text,"sampled-at=dump"));
    } else if(strstr(text,"HISTORY_END"))++log_end;
    else assert(0);
    if(log_begin==1 && !inside_reentry) {
        inside_reentry=1;exec();inside_reentry=0;
    }
}
int main(int argc,char **argv)
{
    assert(argc==2 && sizeof(AhvProcessObserverEvent)==48);
    const char *scenario=argv[1];
#if defined(AHV_OBSERVER_ACTIVATION_CALLER_GUARD) && AHV_OBSERVER_ACTIVATION_CALLER_GUARD
    if(!strncmp(scenario,"guard-",6)) {
        guard_scenario(scenario);printf("PASS process-observer %s\n",scenario);return 0;
    }
#endif
    if(!strcmp(scenario,"forward")) {
        exec_result=0;exec();exec_result=-2;exec();exec_result=37;exec();
        image_result=0;assert(!ahv_observer_image_wrapper(image));
        image_result=-9;assert(ahv_observer_image_wrapper(image)==-9);
        hw_result=-11;query();assert(exec_calls==3 && image_calls==2 && hw_calls==1);
        AhvProcessObserverSnapshot s=snapshot();assert(s.count==4 && s.exec_instances==1 && s.scoped_instances==1);
        assert(event(0).kind==1 && event(1).result==-2 && event(2).kind==2 && event(3).result==-11);
        assert(event(0).tick==UINT64_C(0x1234567800000000));
    } else if(!strcmp(scenario,"names")) {
        const char *names[]={"lockdown","lockdowndX","Lockdownd","SpringBoard","",0};
        for(unsigned i=0;i<sizeof(names)/sizeof(names[0]);++i) { process.name=names[i];exec();query(); }
        current=0;process.name="lockdownd";
        assert(!ahv_observer_image_wrapper(image));query();
        assert(snapshot().count==0);
        current=&process;process.name="prior";mutate_on_exec=1;exec();assert(snapshot().count==1);
        process.name="changed";assert(!strcmp(event(0).name,"lockdownd"));
    } else if(!strcmp(scenario,"oid")) {
        assert(!ahv_observer_hw_machine_wrapper((void *)0x1111,arguments,1,return_values));
        assert(!ahv_observer_hw_machine_wrapper((void *)(uintptr_t)AHV_OBSERVER_HW_MACHINE_OID,
            arguments,2,return_values));
        current=&other;query();current=&process;query();
        assert(hw_calls==4 && snapshot().count==1 && !snapshot().exec_instances);
    } else if(!strcmp(scenario,"instances")) {
        query();process.pid=20;process.version=9;query();assert(snapshot().scoped_instances==2);
        assert(!snapshot().exec_instances && !snapshot().exec_restarts_lower_bound);
        exec();assert(!ahv_observer_image_wrapper(image));exec();assert(snapshot().exec_instances==1);
        process.version=10;exec();process.version=9;exec();
        process.pid=21;exec();AhvProcessObserverSnapshot s=snapshot();
        assert(s.exec_instances==3 && s.exec_restarts_lower_bound==2 && s.scoped_instances==2);
        assert(s.coverage_qualified==(AHV_OBSERVER_START_FLAGS==1));
    } else if(!strcmp(scenario,"status")) {
        ahv_observer_exit_prepare_normal(&process,UINT32_C(0x4200));
        assert(prepare_calls==1 && prepared==0x4200 && event(0).kind==4 && event(0).raw_status==0x4200);
        process.name="lockdownd";ahv_observer_exit_prepare_normal(&process,UINT32_C(0x8b));
        process.name="lockdownd";ahv_observer_exit_prepare_fallback(&process,0);
        assert(prepare_calls==3 && prepared==0 && event(1).raw_status==0x8b && event(2).kind==5);
        process.name="lockdownd";ahv_observer_exit_prepare_fallback(&process,UINT32_C(0x9900));
        assert(prepare_calls==4 && prepared==0x9900 && event(3).raw_status==0x9900);
        assert(snapshot().exec_instances==0);
    } else if(!strcmp(scenario,"overflow")) {
        for(unsigned i=0;i<70;++i) { process.version=i;exec(); }
        AhvProcessObserverSnapshot s=snapshot();assert(s.count==64 && s.attempted==70 && s.overflow==6);
        assert(s.exec_instances==64 && s.exec_restarts_lower_bound==63 && !s.coverage_qualified);
        for(unsigned i=0;i<64;++i)assert(event(i).version==i);
        AhvProcessObserverEvent e,before;memset(&e,0xcc,sizeof(e));before=e;
        assert(ahv_observer_copy_event(64,&e)==-1 && !memcmp(&e,&before,sizeof(e)));
        assert(s.max_retained_sequence==64 && s.sampled_tick>event(63).tick);
    } else if(!strcmp(scenario,"nested")) {
        reenter=1;exec();AhvProcessObserverSnapshot s=snapshot();
        assert(s.count==1 && s.attempted==1 && s.contention_dropped==1 && !s.coverage_qualified);
        assert(event(0).kind==1 && hw_calls==1);
    } else if(!strcmp(scenario,"dump")) {
        exec();exec();AhvProcessObserverSnapshot at_syn=snapshot();assert(at_syn.count==2);
        process.version=8;exec();process.version=9;exec();
        ahv_observer_dump_until(log_output,at_syn.count);
        assert(log_events==2 && log_begin==1 && log_summary==1 && log_end==1);
        assert(snapshot().count>at_syn.count && at_syn.exec_instances==1);
        unsigned before_count=snapshot().count;ahv_observer_dump(0);assert(snapshot().count==before_count);
    } else if(!strcmp(scenario,"outputs")) {
        assert(ahv_observer_snapshot(0)==-1 && ahv_observer_copy_event(0,0)==-1);
        AhvProcessObserverEvent e,before;memset(&e,0xaa,sizeof(e));before=e;
        assert(ahv_observer_copy_event(0,&e)==-1 && !memcmp(&e,&before,sizeof(e)));
    } else assert(0);
    printf("PASS process-observer %s\n",scenario);return 0;
}
