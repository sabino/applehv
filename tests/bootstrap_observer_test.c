/* SPDX-License-Identifier: MIT */
/* Original synthetic stock-forwarding/continuation fixture; no firmware execution. */
#include "native_bootstrap_observer.h"
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
static const char *scenario;
static uint8_t user[512];
static uint32_t args[9]={0x10000,3,168,48,0x7777,0,0,0x12345678,0xabcdef01};
static uint32_t thread=0x12000,version=7;
static unsigned irq_enabled=1,refs,releases,live,callbacks,trap_calls,put_calls,copy_calls,reply_written,prints;
static int continuing;
static jmp_buf continuation;
static void w(unsigned o,uint32_t v){for(unsigned i=0;i<4;i++)user[o+i]=(uint8_t)(v>>(8*i));}
static int is(const char *s){return !strcmp(scenario,s);}
unsigned fake_irq(unsigned v){unsigned old=irq_enabled;irq_enabled=v;return old;}
int fake_context(void){return !is("wrong-context");}
void *fake_proc(void){return (void *)(uintptr_t)0x11000;}
void *fake_thread(void){return (void *)(uintptr_t)thread;}
unsigned fake_pid(void *p){assert(p==fake_proc());return 22;}
unsigned fake_version(void *p){assert(p==fake_proc());return version;}
const char *fake_name(void *p){assert(p==fake_proc());return is("wrong-process")?"lockdownd":"CommCenter";}
void fake_reference(void *t){assert(irq_enabled && (uintptr_t)t==thread);++refs;++live;}
void fake_release(void *t){assert(irq_enabled && (uintptr_t)t==0x12000 && live);++releases;--live;}
void fake_capture(void *p,void *t,unsigned pid,unsigned v)
{assert(irq_enabled && p==fake_proc() && t==fake_thread() && pid==22 && v==7);++callbacks;}
uint64_t fake_tick(void){static uint64_t tick=99;return ++tick;}
int fake_copy(uint32_t u,void *b,uint32_t n)
{
 assert(irq_enabled && n<=168 && u>=0x10000 && u+n<=0x10200);++copy_calls;
 if(is("request-copy-fault") && !reply_written)return 14;
 if(is("reply-copy-fault") && reply_written)return 14;
 if(is("freeze-during-copy") && !reply_written)assert(!ahv_bootstrap_release());
 memcpy(b,user+u-0x10000,n);return 0;
}
static void request(void)
{
 memset(user,0,sizeof(user));w(0,0x1513);w(4,0xaaaaaaaa); /* Uninitialized header size is not send size. */
 w(12,0x7777);w(20,402);user[28]=1;memcpy(user+32,"com.apple.commcenter",20);
 if(is("wrong-id"))w(20,401);
 if(is("wrong-service"))memcpy(user+32,"com.apple.unrelated",20);
 if(is("wrong-receive"))args[4]=0x7778;
 if(is("timed"))args[5]=100;
 reply_written=0;
}
int fake_put(uint32_t u,void *k,uint32_t n)
{
 assert(irq_enabled && u==0x10000 && k==(void *)(uintptr_t)0x14000 && n==48);++put_calls;
 if(is("put-failure"))return 0x10004008;
 memset(user,0,48);w(0,0x80000012);w(4,40);w(12,0x7777);w(20,502);w(24,1);w(28,0x8899);user[38]=16;
 if(is("remote-error") || is("zero-error")) {w(0,0x12);w(4,36);w(24,0);w(28,1);w(32,is("zero-error")?0:1100);}
 if(is("wrong-reply-port"))w(12,0x8888);
 if(is("bad-descriptor"))user[38]=17;
 if(is("send-once")) {w(0,0x12);w(4,24);w(20,71);}
 reply_written=1;return 0;
}
int fake_trap(void *p)
{
 assert(irq_enabled && p==args);++trap_calls;
 assert(args[7]==0x12345678);args[8]=0; /* Stock trap's overwrite argument reset. */
 if(is("trap-failure"))return 42;
 if(is("freeze-during-trap"))assert(!ahv_bootstrap_release());
 if(continuing)longjmp(continuation,1); /* Stock continuation discards wrapper frame. */
 if(is("inline"))return fake_put(0x10000,(void *)(uintptr_t)0x14000,48);
 return ahv_bootstrap_ipc_put(0x10000,(void *)(uintptr_t)0x14000,48);
}
static void print(const char *format,...)
{assert(irq_enabled && !live);++prints;(void)format;}
int main(int argc,char **argv)
{
 assert(argc==2);scenario=argv[1];request();
 int continued=is("continuation") || is("freeze-pending") || is("late-put") || is("wrong-thread") || is("version-change") || is("overflow");
 if(continued) {
  unsigned n=is("overflow")?9:1;
  for(unsigned i=0;i<n;i++) {
   request();continuing=1;
   if(!setjmp(continuation)){(void)ahv_bootstrap_mach_msg(args);assert(0);}
  }
  continuing=0;
  if(is("late-put"))assert(!ahv_bootstrap_release());
  if(is("wrong-thread"))thread=0x12004;
  if(is("version-change"))version=8;
  if(!is("freeze-pending"))assert(!ahv_bootstrap_ipc_put(0x10000,(void *)(uintptr_t)0x14000,48));
  thread=0x12000;version=7;
 } else {
  int r=ahv_bootstrap_mach_msg(args);
  assert(r==(is("trap-failure")?42:(is("put-failure")?0x10004008:0)));
 }
 const AhvBootstrapReport *r=ahv_bootstrap_report();assert(r->abi==1 && r->bytes==sizeof(*r));
 assert(irq_enabled && trap_calls==(is("overflow")?9u:1u));
#if defined(AHV_USB_BOOTSTRAP_OBSERVER) && AHV_USB_BOOTSTRAP_OBSERVER == 1
 assert(r->enabled);
 int rejected=is("freeze-during-copy") || is("wrong-context") || is("wrong-process") || is("wrong-id") || is("wrong-service") || is("request-copy-fault") || is("wrong-receive") || is("timed");
 if(rejected)assert(!r->count && !refs && !callbacks);
 else {
  assert(r->count==(is("overflow")?8u:1u) && callbacks==(is("overflow")?8u:1u));
  const AhvBootstrapEvent *e=&r->events[r->count-1];
  if(is("overflow"))assert(r->overflow==1 && !live && e->status==AHV_BOOTSTRAP_SUPERSEDED);
  else if(is("freeze-pending") || is("wrong-thread") || is("version-change"))assert(live==1 && e->status==AHV_BOOTSTRAP_PENDING);
  else if(is("late-put") || is("freeze-during-trap"))assert(!live && e->status==AHV_BOOTSTRAP_FROZEN_UNKNOWN);
  else if(is("remote-error"))assert(!live && e->status==AHV_BOOTSTRAP_REMOTE_ERROR && e->retcode_valid && e->retcode==1100);
  else if(is("zero-error") || is("wrong-reply-port") || is("bad-descriptor") || is("send-once"))assert(!live && e->status==AHV_BOOTSTRAP_MALFORMED_REPLY);
  else if(is("trap-failure"))assert(!live && e->status==AHV_BOOTSTRAP_TRAP_ERROR && e->trap_result==42);
  else if(is("put-failure"))assert(!live && e->status==AHV_BOOTSTRAP_PUT_ERROR && e->put_result==0x10004008);
  else if(is("reply-copy-fault"))assert(!live && e->status==AHV_BOOTSTRAP_COPY_ERROR && e->reply_copy_error==14);
  else assert(!live && e->status==AHV_BOOTSTRAP_SUCCESS && e->service_port==0x8899 && !e->retcode_valid);
  assert(e->request_header_size==0xaaaaaaaa);
  if(is("freeze-during-trap"))assert(!e->trap_return_valid);
  if(is("continuation"))assert(!e->trap_return_valid && e->put_return_valid);
  if(is("inline"))assert(e->trap_return_valid && !e->put_return_valid);
  AhvBootstrapStatus s;assert(!ahv_bootstrap_status(22,7,&s));assert(s.observed_requests==r->count);
  assert(!ahv_bootstrap_status(23,7,&s) && !s.observed_requests && !s.successes);
 }
#else
 assert(!r->count && !refs && !callbacks && !copy_calls);
#endif
 assert(!ahv_bootstrap_release() && !live && refs==releases && r->frozen);
 ahv_bootstrap_dump(print);assert(prints==r->count+2);
 unsigned prior=refs;assert(!ahv_bootstrap_release() && refs==prior);
 puts("SYNTHETIC_BOOTSTRAP_OBSERVER_PASS");return 0;
}
