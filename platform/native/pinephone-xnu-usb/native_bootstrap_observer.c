/* SPDX-License-Identifier: MIT */
#include "native_bootstrap_observer.h"
#include "bootstrap_abi.h"
#if defined(AHV_USB_BOOTSTRAP_OBSERVER) && AHV_USB_BOOTSTRAP_OBSERVER != 0 && AHV_USB_BOOTSTRAP_OBSERVER != 1
#error AHV_USB_BOOTSTRAP_OBSERVER must be absent, zero or one
#endif
#if defined(AHV_USB_BOOTSTRAP_OBSERVER) && AHV_USB_BOOTSTRAP_OBSERVER == 1
static AhvBootstrapReport report={.abi=1,.bytes=sizeof(report),.enabled=1};
#else
static AhvBootstrapReport report={.abi=1,.bytes=sizeof(report)};
#endif
#if defined(AHV_USB_BOOTSTRAP_OBSERVER) && AHV_USB_BOOTSTRAP_OBSERVER == 1
static uint32_t lock;
static void *held[AHV_BOOTSTRAP_CAPACITY];
static uint32_t word(const uint8_t *p)
{return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static int exact(const char *p,const char *s,unsigned bound)
{
 if(!p)return 0;
 for(unsigned i=0;i<bound;i++) {if(p[i]!=s[i])return 0;if(!s[i])return 1;}
 return 0;
}
static int enter(unsigned *irq)
{
 *irq=AHV_BOOTSTRAP_IRQ(0);
 uint32_t expected=0;
 if(__atomic_compare_exchange_n(&lock,&expected,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED))return 1;
 ++report.busy_publications; (void)AHV_BOOTSTRAP_IRQ(*irq);return 0;
}
static void leave(unsigned irq)
{__atomic_store_n(&lock,0,__ATOMIC_RELEASE);(void)AHV_BOOTSTRAP_IRQ(irq);}
static int context(void **p,void **t,uint32_t *pid,uint32_t *version)
{
 if(__atomic_load_n(&report.frozen,__ATOMIC_ACQUIRE) || !AHV_BOOTSTRAP_CONTEXT())return 0;
 *p=AHV_BOOTSTRAP_CURRENT_PROCESS();*t=AHV_BOOTSTRAP_CURRENT_THREAD();
 if(!*p || !*t || !exact(AHV_BOOTSTRAP_NAME(*p),"CommCenter",16))return 0;
 *pid=AHV_BOOTSTRAP_PID(*p);*version=AHV_BOOTSTRAP_VERSION(*p);
 return *pid!=0;
}
static int match(const AhvBootstrapEvent *e,void *t,uint32_t pid,uint32_t version,uint32_t u)
{return e->pid==pid && e->version==version && e->thread==(uint32_t)(uintptr_t)t && e->user_buffer==u;}
static void finish(unsigned index,uint32_t sequence,uint32_t status,const uint8_t *b,int copy_error,
                   int put_valid,int put_result)
{
 unsigned irq;if(!enter(&irq))return;
 if(index>=report.count || report.events[index].sequence!=sequence ||
    report.events[index].status!=AHV_BOOTSTRAP_PENDING || report.frozen) {leave(irq);return;}
 AhvBootstrapEvent *e=&report.events[index];
 e->reply_tick=AHV_BOOTSTRAP_TICK();e->reply_copy_error=copy_error;
 if(put_valid) {e->put_return_valid=1;e->put_result=put_result;}
 if(b) {
  e->reply_bits=word(b);e->reply_size=word(b+4);e->reply_id=word(b+20);
  if(word(b+12)!=e->reply_port) {e->status=AHV_BOOTSTRAP_MALFORMED_REPLY;void *release=held[index];held[index]=0;leave(irq);if(release)AHV_BOOTSTRAP_THREAD_RELEASE(release);return;}
  if(e->reply_id==502u && (e->reply_bits&0x80000000u) && e->reply_size==40u) {
   e->descriptor_count=word(b+24);e->service_port=word(b+28);
   e->descriptor_disposition=b[38];e->descriptor_type=b[39];
   if(e->descriptor_count==1 && e->descriptor_disposition==16 && !e->descriptor_type)
    status=AHV_BOOTSTRAP_SUCCESS;
  } else if(e->reply_id==502u && !(e->reply_bits&0x80000000u) && e->reply_size==36u &&
            b[28]==1 && !b[29] && !b[30] && !b[31]) {
   e->retcode=(int32_t)word(b+32);e->retcode_valid=1;
   if(e->retcode)status=AHV_BOOTSTRAP_REMOTE_ERROR;
  }
 }
 e->status=status;void *release=held[index];held[index]=0;
 leave(irq);if(release)AHV_BOOTSTRAP_THREAD_RELEASE(release);
}
static void observe_reply(unsigned index,uint32_t sequence,uint32_t u,uint32_t available,
                          int put_valid,int put_result)
{
 unsigned irq;if(!enter(&irq))return;
 int pending=index<report.count && report.events[index].sequence==sequence && report.events[index].status==AHV_BOOTSTRAP_PENDING && !report.frozen;
 leave(irq);if(!pending)return;
 uint8_t b[40]={0};int rc=0;
 if(put_result) {finish(index,sequence,AHV_BOOTSTRAP_PUT_ERROR,0,0,put_valid,put_result);return;}
 if(available<24) {finish(index,sequence,AHV_BOOTSTRAP_MALFORMED_REPLY,0,0,put_valid,put_result);return;}
 rc=AHV_BOOTSTRAP_COPYIN(u,b,24);
 if(rc) {finish(index,sequence,AHV_BOOTSTRAP_COPY_ERROR,0,rc,put_valid,put_result);return;}
 uint32_t n=word(b+4);
 if((n!=36 && n!=40) || n>available || u>UINT32_MAX-n) {
  finish(index,sequence,AHV_BOOTSTRAP_MALFORMED_REPLY,b,0,put_valid,put_result);return;
 }
 rc=AHV_BOOTSTRAP_COPYIN(u,b,n);
 finish(index,sequence,rc?AHV_BOOTSTRAP_COPY_ERROR:AHV_BOOTSTRAP_MALFORMED_REPLY,
        rc?0:b,rc,put_valid,put_result);
}
int ahv_bootstrap_mach_msg(void *args)
{
 void *p=0,*t=0;uint32_t pid=0,version=0,index=UINT32_MAX,sequence=0;
 uint32_t a[7]={0};
 if(args && context(&p,&t,&pid,&version)) {
  const uint32_t *original=args;for(unsigned i=0;i<7;i++)a[i]=original[i];
  if(a[1]==3 && a[2]==168 && a[3]==48 && !a[5] && !a[6] && a[0]<=UINT32_MAX-168u) {
   uint8_t b[168];int rc=AHV_BOOTSTRAP_COPYIN(a[0],b,sizeof(b));unsigned irq;
   if(enter(&irq)) {
    if(!report.frozen) {
    ++report.candidate_traps;
    if(rc)++report.copy_errors;
    else if(word(b)!=0x1513u || word(b+20)!=402u || word(b+12)!=a[4] ||
            !exact((const char *)b+32,"com.apple.commcenter",128))++report.rejected_requests;
    }
    leave(irq);
   }
   if(!rc && !__atomic_load_n(&report.frozen,__ATOMIC_ACQUIRE) && word(b)==0x1513u && word(b+20)==402u && word(b+12)==a[4] &&
      exact((const char *)b+32,"com.apple.commcenter",128)) {
    AHV_BOOTSTRAP_THREAD_REFERENCE(t);void *old[AHV_BOOTSTRAP_CAPACITY];unsigned old_count=0;
    if(enter(&irq)) {
     if(!report.frozen)++report.matching_requests;
     if(!report.frozen)for(unsigned i=0;i<report.count;i++)if(report.events[i].status==AHV_BOOTSTRAP_PENDING &&
         report.events[i].pid==pid && report.events[i].version==version && report.events[i].thread==(uint32_t)(uintptr_t)t) {
       report.events[i].status=AHV_BOOTSTRAP_SUPERSEDED;
       if(held[i])old[old_count++]=held[i];
       held[i]=0;
      }
     if(!report.frozen && report.count<AHV_BOOTSTRAP_CAPACITY) {
      index=report.count++;sequence=index+1;AhvBootstrapEvent *e=&report.events[index];
      e->sequence=sequence;e->pid=pid;e->version=version;e->thread=(uint32_t)(uintptr_t)t;
      e->user_buffer=a[0];e->reply_port=word(b+12);e->request_tick=AHV_BOOTSTRAP_TICK();
      e->request_bits=word(b);e->request_header_size=word(b+4);e->request_id=word(b+20);
      e->send_size=a[2];e->receive_size=a[3];e->flags_low=word(b+160);e->flags_high=word(b+164);
      held[index]=t;
     } else if(!report.frozen)++report.overflow;
     leave(irq);
    }
    if(index==UINT32_MAX)AHV_BOOTSTRAP_THREAD_RELEASE(t);
    for(unsigned i=0;i<old_count;i++)AHV_BOOTSTRAP_THREAD_RELEASE(old[i]);
    /* Current context is borrowed; receiver independently owns/revalidates refs.
     * Invocation is outside publication/IRQ exclusion, before the real trap. */
#ifdef AHV_BOOTSTRAP_CAPTURE_MAIN
    if(index!=UINT32_MAX && !__atomic_load_n(&report.frozen,__ATOMIC_ACQUIRE))AHV_BOOTSTRAP_CAPTURE_MAIN(p,t,pid,version);
#endif
   }
  }
 }
 int result=AHV_BOOTSTRAP_REAL_TRAP(args);
 if(index!=UINT32_MAX) {
  unsigned irq;if(enter(&irq)) {
   if(!report.frozen) {AhvBootstrapEvent *e=&report.events[index];e->trap_return_valid=1;e->trap_result=result;}
   leave(irq);
  }
  if(result)finish(index,sequence,AHV_BOOTSTRAP_TRAP_ERROR,0,0,0,0);
  else observe_reply(index,sequence,a[0],a[3],0,0);
 }
 return result;
}
int ahv_bootstrap_ipc_put(uint32_t u,void *kmsg,uint32_t bytes)
{
 void *p=0,*t=0;uint32_t pid=0,version=0,index=UINT32_MAX,sequence=0;
 if(context(&p,&t,&pid,&version)) {
  unsigned irq;if(enter(&irq)) {
   if(!report.frozen)for(unsigned i=0;i<report.count;i++)if(report.events[i].status==AHV_BOOTSTRAP_PENDING &&
      match(&report.events[i],t,pid,version,u)) {index=i;sequence=report.events[i].sequence;break;}
   leave(irq);
  }
 }
 int result=AHV_BOOTSTRAP_REAL_PUT(u,kmsg,bytes);
 if(index!=UINT32_MAX)observe_reply(index,sequence,u,bytes,1,result);
 return result;
}
int ahv_bootstrap_release(void)
{
 void *release[AHV_BOOTSTRAP_CAPACITY];unsigned n=0,irq;if(!enter(&irq))return -2;
 report.frozen=1;
 for(unsigned i=0;i<report.count;i++) {
  if(report.events[i].status==AHV_BOOTSTRAP_PENDING)report.events[i].status=AHV_BOOTSTRAP_FROZEN_UNKNOWN;
  if(held[i])release[n++]=held[i];
  held[i]=0;
 }
 leave(irq);for(unsigned i=0;i<n;i++)AHV_BOOTSTRAP_THREAD_RELEASE(release[i]);
 return 0;
}
void ahv_bootstrap_freeze(void){(void)ahv_bootstrap_release();}
int ahv_bootstrap_status(uint32_t pid,uint32_t version,AhvBootstrapStatus *out)
{
 if(!out)return -1;
 unsigned irq;if(!enter(&irq))return -2;
 AhvBootstrapStatus s={0};s.global_overflow=report.overflow;
 for(unsigned i=0;i<report.count;i++) {
  const AhvBootstrapEvent *e=&report.events[i];if(e->pid!=pid || e->version!=version)continue;
  ++s.observed_requests;s.last_status=e->status;s.last_sequence=e->sequence;s.last_rc=0;s.last_rc_valid=0;
  if(e->status==AHV_BOOTSTRAP_SUCCESS)++s.successes;
  else if(e->status==AHV_BOOTSTRAP_PENDING)++s.pending;
  else if(e->status==AHV_BOOTSTRAP_REMOTE_ERROR || e->status==AHV_BOOTSTRAP_TRAP_ERROR || e->status==AHV_BOOTSTRAP_PUT_ERROR || e->status==AHV_BOOTSTRAP_COPY_ERROR) {
   ++s.errors;s.last_rc_valid=1;
   s.last_rc=e->status==AHV_BOOTSTRAP_REMOTE_ERROR?e->retcode:(e->status==AHV_BOOTSTRAP_TRAP_ERROR?e->trap_result:(e->status==AHV_BOOTSTRAP_PUT_ERROR?e->put_result:e->reply_copy_error));
  } else ++s.unknown;
 }
 *out=s;leave(irq);return 0;
}
#else
int ahv_bootstrap_mach_msg(void *args){return AHV_BOOTSTRAP_REAL_TRAP(args);}
int ahv_bootstrap_ipc_put(uint32_t u,void *kmsg,uint32_t bytes){return AHV_BOOTSTRAP_REAL_PUT(u,kmsg,bytes);}
int ahv_bootstrap_release(void){report.frozen=1;return 0;}
void ahv_bootstrap_freeze(void){(void)ahv_bootstrap_release();}
int ahv_bootstrap_status(uint32_t p,uint32_t v,AhvBootstrapStatus *out)
{(void)p;(void)v;(void)out;return -1;}
#endif
const AhvBootstrapReport *ahv_bootstrap_report(void){return &report;}

void ahv_bootstrap_dump(AhvBootstrapLogPrint log)
{
 if(!log)return;
 if(!report.frozen) {log("AHV_USB_BOOTSTRAP_UNFROZEN\n");return;}
 log("AHV_USB_BOOTSTRAP_BEGIN abi=%u enabled=%u count=%u matching=%u candidates=%u overflow=%u copy_errors=%u rejected=%u busy=%u\n",report.abi,report.enabled,report.count,report.matching_requests,report.candidate_traps,report.overflow,report.copy_errors,report.rejected_requests,report.busy_publications);
 for(unsigned i=0;i<report.count;i++) {const AhvBootstrapEvent *e=&report.events[i];
  log("AHV_USB_BOOTSTRAP_EVENT seq=%u pid=%u version=%u status=%u request_id=%u request_size_raw=%u request_tick=%08x/%08x reply_tick=%08x/%08x trap_valid=%u trap=%d put_valid=%u put=%d copy=%d reply_id=%u reply_size=%u complex=%u descriptors=%u disposition=%u type=%u retcode_valid=%u retcode=%d\n",e->sequence,e->pid,e->version,e->status,e->request_id,e->request_header_size,(uint32_t)(e->request_tick>>32),(uint32_t)e->request_tick,(uint32_t)(e->reply_tick>>32),(uint32_t)e->reply_tick,e->trap_return_valid,e->trap_result,e->put_return_valid,e->put_result,e->reply_copy_error,e->reply_id,e->reply_size,e->reply_bits>>31,e->descriptor_count,e->descriptor_disposition,e->descriptor_type,e->retcode_valid,e->retcode);
 }
 log("AHV_USB_BOOTSTRAP_END count=%u\n",report.count);
}
