/* SPDX-License-Identifier: MIT */
/* Original bounded reader of the canonical stock log in the private RAM COW.
 * log_abi.h is an ignored exact-kernel-hash adapter, admitted by entry guards.
 * A held vnode IOcount pins one file across rotation, not a coherent log epoch. */
#include "native_log_capture.h"
#include "log_abi.h"
static AhvLogReport report={.abi=1};
static uint32_t state;
static uint32_t checksum(const uint8_t *data,uint32_t bytes)
{
    uint32_t result=2166136261u;
    for(uint32_t i=0;i<bytes;++i)result=(result^data[i])*16777619u;
    return result;
}
void ahv_log_calendar(AhvLogCalendar *out)
{
    if(!out)return;
    out->valid=0;out->before_tick=AHV_LOG_TICK();
    AHV_LOG_MICROTIME(&out->calendar);
    out->after_tick=AHV_LOG_TICK();
    out->valid=out->calendar.seconds>=0 && out->calendar.microseconds>=0 &&
               out->calendar.microseconds<1000000 && out->after_tick>=out->before_tick;
}
static void read_window(void *vnode,void *credential,void *process,AhvLogWindow *out)
{
    out->requested=AHV_LOG_WINDOW_BYTES;
    out->residual=(int32_t)out->requested;
    out->read_rc=AHV_LOG_READ(vnode,out->data,(int)out->requested,
                            (int64_t)out->offset,credential,&out->residual,process);
    out->residual_valid=out->residual>=0 && out->residual<=(int32_t)out->requested;
    /* An error may still accompany a valid partial read; retain its bytes and
     * the error separately. A corrupt residual exposes no unproven bytes. */
    if(out->residual_valid)out->bytes=out->requested-(uint32_t)out->residual;
    out->checksum=checksum(out->data,out->bytes);
}
int ahv_log_capture(uint32_t caller_flags)
{
    uint32_t expected=0;
    if(!__atomic_compare_exchange_n(&state,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return -2;
    report.caller_flags=caller_flags;report.result=22;report.lookup_rc=-1;report.put_rc=-1;
    report.windows[0].read_rc=-1;report.windows[1].read_rc=-1;
    report.context_valid=AHV_LOG_SAFE_CONTEXT();
    if(caller_flags!=(AHV_LOG_CALLER_SLEEPABLE|AHV_LOG_RECOVERY_PREPARED) ||
       !report.context_valid)goto publish;
    ahv_log_calendar(&report.begin);
    void *context=AHV_LOG_CURRENT_CONTEXT();
    if(!context)goto ended;
    void *credential=AHV_LOG_CONTEXT_CREDENTIAL(context);
    void *process=AHV_LOG_CONTEXT_PROCESS(context);
    /* Use the current context, never forge credentials or retry as another one. */
    if(!credential || !process)goto ended;
    void *vnode=0;
    report.lookup_rc=AHV_LOG_LOOKUP("/private/var/logs/lockdownd.log",0,&vnode,context);
    if(report.lookup_rc) {report.result=report.lookup_rc;goto ended;}
    if(!vnode)goto ended;
    report.reference_acquired=1;report.vnode_type=AHV_LOG_VTYPE(vnode);
    if(report.vnode_type!=1)goto released;
    report.size_before=AHV_LOG_FILE_SIZE(vnode);
    report.ubc_zero_ambiguous=report.size_before==0;
    if(report.size_before<0 || report.size_before>(int64_t)AHV_LOG_FILE_SIZE_LIMIT)
        goto released;
    report.size_valid=1;
    read_window(vnode,credential,process,&report.windows[0]);
    if(!report.windows[0].read_rc && report.windows[0].residual_valid &&
       !report.windows[0].bytes)report.empty_read_confirmed=1;
    if(report.size_before>(int64_t)AHV_LOG_WINDOW_BYTES) {
        uint64_t offset=(uint64_t)report.size_before-AHV_LOG_WINDOW_BYTES;
        if(offset<AHV_LOG_WINDOW_BYTES)offset=AHV_LOG_WINDOW_BYTES;
        report.windows[1].offset=offset;
        report.middle_omitted=offset>AHV_LOG_WINDOW_BYTES;
        read_window(vnode,credential,process,&report.windows[1]);
    }
    report.size_after=AHV_LOG_FILE_SIZE(vnode);
    report.size_changed=report.size_before!=report.size_after;
    if(report.size_after<0 || report.size_after>(int64_t)AHV_LOG_FILE_SIZE_LIMIT)
        report.size_valid=0;
    report.result=report.windows[0].read_rc;
    if(!report.windows[0].residual_valid)report.result=22;
    if(report.windows[1].requested &&
       (report.windows[1].read_rc || !report.windows[1].residual_valid))
        report.result=report.windows[1].residual_valid?report.windows[1].read_rc:22;
    report.sized_bytes_covered=report.size_valid && !report.size_changed &&
        !report.middle_omitted && !report.result &&
        report.windows[0].bytes+report.windows[1].bytes==(uint64_t)report.size_before &&
        (report.size_before!=0 || report.empty_read_confirmed);
released:
    report.put_rc=AHV_LOG_PUT(vnode);report.reference_released=report.put_rc==0;
    if(report.put_rc) {report.result=report.put_rc;report.sized_bytes_covered=0;}
ended:
    ahv_log_calendar(&report.end);
publish:
    report.published=1;__atomic_store_n(&state,2,__ATOMIC_RELEASE);return report.result;
}
const AhvLogReport *ahv_log_report(void)
{return __atomic_load_n(&state,__ATOMIC_ACQUIRE)==2?&report:0;}
static void calendar(AhvLogPrint log,const char *edge,const AhvLogCalendar *a)
{
    log("AHV_USB_LOG_CALENDAR edge=%s valid=%u before=%08x/%08x after=%08x/%08x seconds=%d microseconds=%d\n",
        edge,a->valid,(uint32_t)(a->before_tick>>32),(uint32_t)a->before_tick,
        (uint32_t)(a->after_tick>>32),(uint32_t)a->after_tick,
        a->calendar.seconds,a->calendar.microseconds);
}
void ahv_log_dump(AhvLogPrint log)
{
    if(!log)return;
    const AhvLogReport *r=ahv_log_report();
    log("AHV_USB_LOG_BEGIN abi=1 available=%u capacity=%u size_limit=%u path=private-var-logs-lockdownd\n",
        r!=0,AHV_LOG_BYTE_CAPACITY,AHV_LOG_FILE_SIZE_LIMIT);
    if(r) {
        log("AHV_USB_LOG_RESULT rc=%d caller_flags=%u context_valid=%u lookup_rc=%d vnode_type=%u acquired=%u put_rc=%d released=%u size_before=%08x/%08x size_after=%08x/%08x size_valid=%u size_changed=%u ubc_zero_ambiguous=%u empty_read_confirmed=%u middle_omitted=%u sized_bytes_covered=%u atomic_snapshot=0 rotation_unobserved=1 logging_enable_unobserved=1\n",
            r->result,r->caller_flags,r->context_valid,r->lookup_rc,r->vnode_type,
            r->reference_acquired,r->put_rc,r->reference_released,
            (uint32_t)((uint64_t)r->size_before>>32),(uint32_t)r->size_before,
            (uint32_t)((uint64_t)r->size_after>>32),(uint32_t)r->size_after,
            r->size_valid,r->size_changed,r->ubc_zero_ambiguous,r->empty_read_confirmed,
            r->middle_omitted,r->sized_bytes_covered);
        calendar(log,"begin",&r->begin);calendar(log,"end",&r->end);
        for(unsigned w=0;w<2;++w) {
            const AhvLogWindow *p=&r->windows[w];
            log("AHV_USB_LOG_WINDOW index=%u offset=%08x/%08x requested=%u rc=%d residual=%d residual_valid=%u bytes=%u fnv1a=%08x\n",
                w,(uint32_t)(p->offset>>32),(uint32_t)p->offset,p->requested,p->read_rc,
                p->residual,p->residual_valid,p->bytes,p->checksum);
            for(uint32_t start=0;start<p->bytes;start+=128) {
                static const char digits[]="0123456789abcdef";
                uint32_t count=p->bytes-start;if(count>128)count=128;
                char hex[257];
                for(uint32_t i=0;i<count;++i) {
                    hex[2*i]=digits[p->data[start+i]>>4];
                    hex[2*i+1]=digits[p->data[start+i]&15];
                }
                hex[2*count]=0;
                log("AHV_USB_LOG_DATA window=%u start=%u bytes=%u hex=%s\n",w,start,count,hex);
            }
        }
    }
    log("AHV_USB_LOG_END available=%u\n",r!=0);
}
