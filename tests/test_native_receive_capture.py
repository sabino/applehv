"""Scoped kernel receive forwarding, bounded evidence and ownership."""
from pathlib import Path
import os, subprocess, tempfile, unittest
from test_native_snapshot import HEADER as SNAP
ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'platform/native/pinephone-xnu-usb'
THREAD='''
int safe(void);void *current_proc(void);void *current_thread(void);
#define AHV_THREAD_SAFE_CONTEXT safe
#define AHV_THREAD_CURRENT_PROCESS current_proc
#define AHV_THREAD_CURRENT current_thread
'''
ABI='''
int option(void *,int *,int *);int real_recv(void *,const uint32_t *,int32_t *,unsigned);
#define AHV_RECEIVE_NREAD option
#define AHV_RECEIVE_REAL(p,a,r) real_recv(p,a,r,0)
#define AHV_RECEIVE_REAL_NOCANCEL(p,a,r) real_recv(p,a,r,1)
'''
FIXTURE=r'''
#include "native_receive_capture.h"
#include "native_thread_capture.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static const char *mode;static int process,thread,file,socket,foreign;
static unsigned held,dropped,forwarded,claimed,nested;
static uint32_t args[6]={7,0x12345000,4660,0,0,0};
static int is(const char *s){return !strcmp(mode,s);}
int safe(void){return !is("unsafe");}
void *current_proc(void){return &process;}
void *current_thread(void){return &thread;}
uint32_t fake_pid(void *p){assert(p==&process);return 18;}
uint32_t fake_version(void *p){assert(p==&process);return 1018;}
uint32_t fake_exiting(void *p){assert(p==&process);return is("exiting");}
const char *fake_name(void *p){assert(p==&process);return is("name")?"lockdowndX":"lockdownd";}
int fake_fp(void *p,unsigned fd,void **f,void **s){assert(p==&process && fd==7);if(is("no-file"))return 9;*f=&file;*s=is("no-socket")?0:&socket;++held;return 0;}
int fake_drop(void *p,unsigned fd,void *f){assert(p==&process && fd==7 && f==&file && held==1);--held;++dropped;return is("drop-error")?16:0;}
int fake_type(void *s,int *d,int *t,int *pr){assert(s==&socket && held);*d=2;*t=1;*pr=6;return is("type-error")?22:0;}
int fake_sock_name(void *s,void *b,unsigned n){assert(s==&socket && held && n==128);unsigned char a[8]={16,2,0xf2,0x7e,127,0,0,1};if(is("port"))a[3]--;if(is("address"))a[4]=10;memcpy(b,a,8);return 0;}
int fake_listen(void *s,int *a,int *n){assert(s==&socket && held && *n==4);*a=is("listener");return 0;}
uint64_t fake_tick(void){static uint64_t tick;return ++tick;}
int option(void *s,int *v,int *n){assert(s==&socket && held && *n==4);if(is("option-error"))return 42;*v=4660;return 0;}
void ahv_thread_capture_usb(void *p,void *t,uint32_t pid,uint32_t ver){assert(p==&process && t==&thread && pid==18 && ver==1018 && !held);++claimed;}
int real_recv(void *p,const uint32_t *a,int32_t *r,unsigned nc){assert((p==&process || p==&foreign) && a==args && !held);++forwarded;assert(nc==(unsigned)is("nocancel") || forwarded>1);if(is("nested") && !nested++){int32_t out;assert(!ahv_receive_wrapper(p,a,&out));}if(is("freeze-in-call"))assert(!ahv_receive_capture_freeze());if(is("errno"))return 35;*r=123;return 0;}
static void log_noop(const char *format,...){(void)format;}
int main(int argc,char **argv){assert(argc==2);mode=argv[1];
 if(is("freeze-before"))assert(!ahv_receive_capture_freeze());
 const void *p=is("foreign")?&foreign:&process;
 int32_t out=9876;
 int rc=is("nocancel")?ahv_receive_nocancel_wrapper((void *)p,args,&out):ahv_receive_wrapper((void *)p,args,&out);
 assert(rc==(is("errno")?35:0));assert(out==(is("errno")?9876:123));assert(!held && forwarded==(is("nested")?2u:1u));
 if(is("overflow"))for(unsigned i=1;i<100;++i)assert(!ahv_receive_wrapper(&process,args,&out));
 if(!is("freeze-before") && !is("freeze-in-call"))assert(!ahv_receive_capture_record(0));
 if(is("freeze-before") || is("freeze-in-call"))assert(!ahv_receive_capture_record(0) || is("freeze-in-call"));
 assert(!ahv_receive_capture_freeze());
 const AhvReceiveCall *r=ahv_receive_capture_record(0);
 int skip=is("unsafe")||is("exiting")||is("name")||is("no-file")||is("no-socket")||is("drop-error")||is("type-error")||is("port")||is("address")||is("listener")||is("foreign")||is("freeze-before");
 if(skip)assert(!r && !claimed);
 else {assert(r && r->pid==18 && r->version==1018 && r->fd==7 && r->requested==4660);assert(r->nocancel==(unsigned)is("nocancel"));assert(r->nread_rc==(is("option-error")?42:0));assert(r->nread==(is("option-error")?-1:4660));if(is("freeze-in-call"))assert(!r->finished);else {assert(r->finished && r->result==rc && r->returned==(is("errno")?-1:123));}}
 if(is("overflow"))assert(ahv_receive_capture_record(95) && !ahv_receive_capture_record(96));
 if(is("nested"))assert(ahv_receive_capture_record(1)->finished);
 AhvReceiveCall saved={0};if(r)saved=*r;
 ahv_receive_capture_dump(log_noop);assert(!ahv_receive_wrapper(&process,args,&out) || is("errno"));
 if(r)assert(!memcmp(&saved,r,sizeof(saved)));
 assert(!held);puts("SYNTHETIC_NATIVE_RECEIVE_PASS");}
'''
# The adapter uses the same existing synthetic snapshot ABI signatures.
class NativeReceiveCaptureTests(unittest.TestCase):
 def test_forwarding_scope_freeze_and_bounded_records(self):
  with tempfile.TemporaryDirectory(prefix='ahv-receive-') as tmp:
   d=Path(tmp);(d/'snapshot_abi.h').write_text(SNAP);(d/'thread_abi.h').write_text(THREAD);(d/'receive_abi.h').write_text(ABI);(d/'fixture.c').write_text(FIXTURE)
   binary=d/'fixture'
   c=['cc','-std=c17','-Wall','-Wextra','-Werror','-DAHV_USB_RECEIVE_CAPTURE=1','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I',str(d),'-I',str(SOURCE),str(d/'fixture.c'),str(SOURCE/'native_receive_capture.c'),'-o',str(binary)]
   result=subprocess.run(c,text=True,capture_output=True);self.assertEqual(result.returncode,0,result.stderr)
   for case in ('normal','nocancel','errno','unsafe','exiting','name','foreign','no-file','no-socket','drop-error','type-error','port','address','listener','option-error','freeze-before','freeze-in-call','nested','overflow'):
    with self.subTest(case=case):
     r=subprocess.run([str(binary),case],text=True,capture_output=True,timeout=15,env={**os.environ,'ASAN_OPTIONS':'detect_leaks=0'})
     self.assertEqual(r.returncode,0,r.stderr);self.assertEqual(r.stdout.strip(),'SYNTHETIC_NATIVE_RECEIVE_PASS')
