/* SPDX-License-Identifier: MIT */
/* Original exact-build main-thread observer. No raw proc/task/thread/map
 * traversal: references/getters/stop-state/read/resume use selected stock APIs. */
#include "native_thread_capture.h"
#include "thread_abi.h"
typedef struct {
    void *thread,*task,*map,*process;
    uint32_t pid,version,state;
} ThreadHolder;
static ThreadHolder lockdown,commcenter;
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
static ThreadHolder usb_worker;
#endif
static uint32_t gate;
static int acquire(void)
{
    uint32_t idle=0;
    return __atomic_compare_exchange_n(&gate,&idle,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED);
}
static void unlock(void) {__atomic_store_n(&gate,0,__ATOMIC_RELEASE);}
static int exact_name(void *process,const char *expected)
{
    const char *name=AHV_THREAD_PROCESS_NAME(process);
    if(!name)return 0;
    for(unsigned i=0;;++i) {
        if(name[i]!=expected[i])return 0;
        if(!expected[i])return 1;
    }
}
static void claim(ThreadHolder *holder,void *process,void *thread,
                  uint32_t pid,uint32_t version,const char *name)
{
    if(!process || !thread || !pid || !version || !AHV_THREAD_SAFE_CONTEXT() ||
       thread!=AHV_THREAD_CURRENT() || process!=AHV_THREAD_CURRENT_PROCESS() ||
       !exact_name(process,name) || pid!=AHV_THREAD_PROCESS_PID(process) ||
       version!=AHV_THREAD_PROCESS_VERSION(process) || !acquire())return;
    if(holder->state)goto done;
    holder->state=1;
    /* This is the running current-owned thread. Its owned parent task cannot
     * disappear before our thread ref. Extra task/map refs are kept separately
     * and dropped in reverse order, using exact stock lifetime semantics. */
    AHV_THREAD_REFERENCE(thread);
    void *task=AHV_THREAD_TASK(thread);
    if(!task) {AHV_THREAD_DEALLOCATE(thread);goto failed;}
    AHV_THREAD_TASK_REFERENCE(task);
    void *map=AHV_THREAD_TASK_MAP(task);
    if(!map) {AHV_THREAD_TASK_DEALLOCATE(task);AHV_THREAD_DEALLOCATE(thread);goto failed;}
    AHV_THREAD_MAP_REFERENCE(map);
    holder->thread=thread;holder->task=task;holder->map=map;holder->process=process;
    holder->pid=pid;holder->version=version;holder->state=2;goto done;
failed:
    holder->state=0;
done:
    unlock();
}
void ahv_thread_capture_main(const AhvProcessObserverQuery *q,void *thread)
{
    if(!q || q->reason!=AHV_QUERY_OTHER_CALLER || q->copyin_error ||
       q->caller_pc!=AHV_THREAD_MAIN_CALLER_PC)return;
    claim(&lockdown,AHV_THREAD_CURRENT_PROCESS(),thread,q->pid,q->version,"lockdownd");
}
void ahv_thread_capture_commcenter(void *process,void *thread,uint32_t pid,uint32_t version)
{
    /* Caller supplies the exact-build, unique main bootstrap-checkin proof.
     * It must invoke this before IPC/publication locks, in current context. */
    claim(&commcenter,process,thread,pid,version,"CommCenter");
}
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
void ahv_thread_capture_usb(void *process,void *thread,uint32_t pid,uint32_t version)
{claim(&usb_worker,process,thread,pid,version,"lockdownd");}
#endif
static int user_words(uint32_t address)
{return address>=0x1000u && address<=0xbffffff8u && !(address&3u);}
static void frames(ThreadHolder *holder,AhvPeriodicThread *row)
{
    uint32_t sp=row->regs[13],fp=row->regs[7];
    row->read_result=22;row->flags|=AHV_THREAD_R7_FRAME_CANDIDATES;
    if(!user_words(sp))goto partial;
    for(unsigned i=0;i<8;++i) {
        if(!user_words(fp) || fp<sp || fp-sp>65536u) {row->read_result=22;goto partial;}
        uint32_t pair[2]={0,0};
        row->read_result=AHV_THREAD_MAP_READ(holder->map,fp,pair,sizeof(pair));
        if(row->read_result)goto partial;
        /* Keep return-address bits as read. They are candidates: mixed ARM/
         * Thumb frames and omitted frame pointers need offline interpretation. */
        if(pair[1]<0x1000u || pair[1]>=0xc0000000u) {row->read_result=22;goto partial;}
        row->frames[row->frame_count++]=pair[1];
        if(!pair[0])return;
        if(pair[0]<=fp) {row->read_result=22;goto partial;}
        fp=pair[0];
    }
    row->flags|=AHV_THREAD_FRAME_CAP;
partial:
    row->flags|=AHV_THREAD_FRAME_PARTIAL;
}
static void sample(ThreadHolder *holder,void *process,AhvPeriodicThread *row,const char *name)
{
    if(!row)return;
    row->available=0;row->thread_id=0;row->result=-1;row->read_result=-1;
    row->flags=0;row->word_count=0;row->frame_count=0;
    for(unsigned i=0;i<17;++i)row->regs[i]=0;
    for(unsigned i=0;i<8;++i)row->frames[i]=0;
    if(!acquire())
        {row->result=-2;return;}
    if(holder->state!=2 || !process ||
       !AHV_THREAD_SAFE_CONTEXT() || holder->thread==AHV_THREAD_CURRENT() ||
       process!=holder->process || !exact_name(process,name) || AHV_THREAD_PROCESS_EXITING(process) ||
       row->pid!=holder->pid || row->version!=holder->version ||
       AHV_THREAD_PROCESS_PID(process)!=holder->pid ||
       AHV_THREAD_PROCESS_VERSION(process)!=holder->version ||
       AHV_THREAD_TASK(holder->thread)!=holder->task || AHV_THREAD_TASK_MAP(holder->task)!=holder->map ||
       AHV_THREAD_TASK_PROCESS(holder->task)!=process)goto done;
    row->flags=AHV_THREAD_MAIN_GUARD;
    /* Diagnostic identity is this held kernel thread pointer, not a Mach port
     * or a guessed THREAD_IDENTIFIER_INFO value. Parent prints it as thread. */
    row->thread_id=(uint32_t)(uintptr_t)holder->thread;
    row->result=AHV_THREAD_SUSPEND(holder->thread);
    if(row->result)goto done;
    row->flags|=AHV_THREAD_SUSPENDED;
    row->word_count=17;
    row->result=AHV_THREAD_GET_STATE(holder->thread,1,row->regs,&row->word_count);
    if(!row->result && row->word_count==17 &&
       (row->regs[16]&0x21fu)==0x10u && row->regs[15]>=0x1000u && row->regs[15]<0xc0000000u) {
        row->flags|=AHV_THREAD_USER_STATE;row->available=1;frames(holder,row);
    } else if(!row->result)row->result=22;
    /* No early return or logger is allowed between successful suspend/resume. */
    int resumed=AHV_THREAD_RESUME(holder->thread);
    if(resumed) {
        row->available=0;row->flags|=AHV_THREAD_RESUME_FAILED;row->result=resumed;
    } else row->flags|=AHV_THREAD_RESUMED;
done:
    unlock();
}
void ahv_thread_sample(void *process,AhvPeriodicThread *row)
{sample(&lockdown,process,row,"lockdownd");}
void ahv_commcenter_thread_sample(void *process,AhvPeriodicThread *row)
{sample(&commcenter,process,row,"CommCenter");}
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
void ahv_usb_thread_sample(void *process,AhvPeriodicThread *row)
{sample(&usb_worker,process,row,"lockdownd");}
#endif
static void close_holder(ThreadHolder *holder)
{
    uint32_t s=holder->state;holder->state=3;
    if(s==2) {
        AHV_THREAD_MAP_DEALLOCATE(holder->map);AHV_THREAD_TASK_DEALLOCATE(holder->task);
        AHV_THREAD_DEALLOCATE(holder->thread);
        holder->map=0;holder->task=0;holder->thread=0;holder->process=0;
    }
}
int ahv_thread_capture_release(void)
{
    if(!acquire())return -2;
    close_holder(&lockdown);close_holder(&commcenter);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    close_holder(&usb_worker);
#endif
    unlock();return 0;
}
