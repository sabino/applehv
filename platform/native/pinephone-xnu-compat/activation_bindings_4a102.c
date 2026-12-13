/* SPDX-License-Identifier: MIT */
/* Exact-build local activation binding; Apple guards are generated privately. */
#include "spinlock_install.h"
#include "spinlock_launch.h"
#include "activation_patch.h"
#include <stdint.h>
#include <stddef.h>
extern const uint8_t ahv_spinlock_code[], ahv_spinlock_code_end[];
#include "activation_guards_4a102.h"
#define CALL(type, address) ((type)(uintptr_t)(address))
static void (*const task_reference)(void *) = CALL(void (*)(void *),0xc002605fu);
static void (*const task_deallocate)(void *) = CALL(void (*)(void *),0xc00256dfu);
static void *(*const task_map_reference)(void *) = CALL(void *(*)(void *),0xc002b72bu);
static void (*const map_deallocate)(void *) = CALL(void (*)(void *),0xc003dc3du);
static int (*const task_suspend)(void *) = CALL(int (*)(void *),0xc0026289u);
static int (*const task_resume)(void *) = CALL(int (*)(void *),0xc0025987u);
static int (*const copyinmap)(void *,uint32_t,void *,size_t) = CALL(int (*)(void *,uint32_t,void *,size_t),0xc003bd81u);
static int (*const write_user)(void *,const void *,uint32_t,size_t) = CALL(int (*)(void *,const void *,uint32_t,size_t),0xc004488du);
static int (*const vm_allocate)(void *,uint32_t *,uint32_t,int) = CALL(int (*)(void *,uint32_t *,uint32_t,int),0xc004ff5du);
static int (*const vm_deallocate)(void *,uint32_t,uint32_t) = CALL(int (*)(void *,uint32_t,uint32_t),0xc0050011u);
static int (*const vm_protect)(void *,uint32_t,uint32_t,int,uint32_t) = CALL(int (*)(void *,uint32_t,uint32_t,int,uint32_t),0xc0050105u);
static int (*const vm_region_recurse)(void *,uint32_t *,uint32_t *,uint32_t *,uint32_t *,uint32_t *) = CALL(int (*)(void *,uint32_t *,uint32_t *,uint32_t *,uint32_t *,uint32_t *),0xc0050b91u);
static int (*const vm_region)(void *,uint32_t *,uint32_t *,uint32_t,uint32_t *,uint32_t *,uint32_t *) = CALL(int (*)(void *,uint32_t *,uint32_t *,uint32_t,uint32_t *,uint32_t *,uint32_t *),0xc0050b11u);
static void *(*const map_switch)(void *) = CALL(void *(*)(void *),0xc0043085u);
static void (*const kprintf)(const char *,...) = CALL(void (*)(const char *,...),0xc0020307u);
static void (*const panic)(const char *,...) = CALL(void (*)(const char *,...),0xc0019791u);

typedef struct { void *task, *map; uint32_t stage, error, failure_stage, failure_error; } Context;
static int outcome(Context *c,uint32_t stage,int error) { c->stage=stage;c->error=(uint32_t)error;if(error&&!c->failure_stage){c->failure_stage=stage;c->failure_error=(uint32_t)error;}return error; }
static int suspend_cb(void *v) { Context *c=v;return outcome(c,1,task_suspend(c->task)); }
static int resume_cb(void *v) { Context *c=v;return outcome(c,2,task_resume(c->task)); }
static int read_cb(void *v,uint32_t a,void *p,size_t n) { Context *c=v;return outcome(c,3,copyinmap(c->map,a,p,n)); }
static int write_cb(void *v,uint32_t a,const void *p,size_t n) { Context *c=v;return outcome(c,4,write_user(c->map,p,a,n)); }
static int region_cb(void *v,uint32_t a,uint32_t *prot,uint32_t *max) {
 Context *c=v;uint32_t address=a,size=0,info[9],count=9,object=0;
 int result=vm_region(c->map,&address,&size,9,info,&count,&object);
 if (!result && (count!=9 || address>a || size<4 || address+size<a+4 || address+size<address)) result=1;
 if (!result) {*prot=info[0];*max=info[1];}
 if(!result && a==0x30095ff0u && info[4]) {
  uint32_t leaf=a,leaf_size=0,leaf_info[16],leaf_count=16,depth=32;
  result=vm_region_recurse(c->map,&leaf,&leaf_size,&depth,leaf_info,&leaf_count);
  if(!result && (leaf_count!=16 || leaf_info[12] || leaf>a || leaf_size<4 || leaf+leaf_size<a+4 || leaf+leaf_size<leaf || leaf_info[0]!=5 || leaf_info[1]!=5))result=1;
  kprintf("AppleHV spinlock submap: outer=%u/%u leaf=%u/%u depth=%u result=%u\n",info[0],info[1],leaf_info[0],leaf_info[1],depth,(uint32_t)result);
 }
 return outcome(c,5,result);
}
static int allocate_cb(void *v,uint32_t entry,uint32_t *out) {
 Context *c=v;int result=1;
 /* Before the shared-library region and within the ARM B displacement. */
 uint32_t base=(entry&~0xffffffu)-0x1000000u;
 for (unsigned i=0;i<16;++i) {uint32_t address=base+i*4096u;
  result=vm_allocate(c->map,&address,4096,0); /* fixed, no overwrite */
  if (!result) {*out=address;break;}
 }
 return outcome(c,6,result);
}
static int deallocate_cb(void *v,uint32_t a) { Context *c=v;return outcome(c,7,vm_deallocate(c->map,a,4096)); }
static int protect_cb(void *v,uint32_t a,uint32_t p,int maximum,int copy) {
 Context *c=v;return outcome(c,8,vm_protect(c->map,a,4096,maximum,p|(copy?16u:0u)));
}
static int sync_cb(void *v,uint32_t a,size_t n) {
 Context *c=v;
 void *old=map_switch(c->map);
 /* All written user pages were faulted and read-verified first. CPU0 alone
  * executes. 32-byte stepping covers each A53 64-byte line at least once. */
 for(uint32_t line=a&~31u;line<a+n;line+=32u)
  __asm__ volatile("mcr p15, 0, %0, c7, c10, 1"::"r"(line):"memory");
 uint32_t zero=0;
 __asm__ volatile("dsb sy\n mcr p15, 0, %0, c7, c5, 0\n dsb sy\n isb"::"r"(zero):"memory");
 map_switch(old);
 return outcome(c,9,0);
}

#ifndef AHV_SPINLOCK_ENABLE_DEFAULT
#define AHV_SPINLOCK_ENABLE_DEFAULT 1u
#endif
volatile uint32_t ahv_spinlock_enable=AHV_SPINLOCK_ENABLE_DEFAULT;
volatile uint32_t ahv_spinlock_installed,ahv_spinlock_inherited,ahv_spinlock_failed;
volatile uint32_t ahv_spinlock_exec_calls,ahv_spinlock_map_calls,ahv_spinlock_not_ready;
volatile uint32_t ahv_spinlock_last[10];
volatile uint32_t ahv_activation_installed,ahv_activation_inherited;
volatile uint32_t ahv_activation_rejected,ahv_activation_failed,ahv_activation_not_ready;
volatile uint32_t ahv_activation_last[8];
static int same(const uint8_t *a,const uint8_t *b,size_t n) { for(size_t i=0;i<n;++i)if(a[i]!=b[i])return 0;return 1; }
static int process_name_is(const char *name,const char *expected_name) {
 for(unsigned i=0;i<16;++i) {
  if(name[i]!=expected_name[i])return 0;
  if(!expected_name[i])return 1;
 }
 return expected_name[16]==0;
}
/* The old input module still calls this address; installation no longer
 * depends on this polling callback or a PID scan. */
__attribute__((section(".text.entry")))
void ahv_native_spinlock_poll(void) { }
static void process_ready(void *vproc,uint32_t event,int syscall_result) {
 if(!ahv_spinlock_enable)return;
 uint8_t *proc=vproc;uint32_t pid=*(uint32_t *)(proc+0x24);
 void *task=*(void **)(proc+0x138);if(!task)return;task_reference(task);
 void *map=task_map_reference(task);if(!map){task_deallocate(task);return;}
 Context context={task,map,0,0,0,0};uint8_t prefix[52];
 char name[17];for(unsigned i=0;i<16;++i)name[i]=(char)proc[0xeb+i];name[16]=0;
 if(process_name_is(name,"lockdownd")||process_name_is(name,"SpringBoard")) {
  uint8_t guard[28];
  int is_lockdownd=process_name_is(name,"lockdownd");
  uint32_t guard_address=is_lockdownd?0x0000ddb0u:0x00073d78u;
  const uint8_t *original=is_lockdownd?lockdownd_original:springboard_original;
  const uint8_t *replacement=is_lockdownd?lockdownd_replacement:springboard_replacement;
  const AhvActivationPatchWord *words=is_lockdownd?lockdownd_words:springboard_words;
  size_t word_count=is_lockdownd?2u:1u;
  int activation_readable=!read_cb(&context,guard_address,guard,sizeof(guard));
  int activation_known=activation_readable&&
   (same(guard,original,sizeof(guard))||same(guard,replacement,sizeof(guard)));
  if(activation_known) {
   AhvActivationPatchVM activation_vm={&context,suspend_cb,resume_cb,read_cb,write_cb,region_cb,protect_cb,sync_cb};
   const AhvActivationPatchSpec activation_spec={words,word_count,1};
   context.failure_stage=0;context.failure_error=0;
   AhvActivationPatchReceipt ar=ahv_activation_patch_install(&activation_vm,&activation_spec);
   if(context.failure_stage){context.stage=context.failure_stage;context.error=context.failure_error;}
   ahv_activation_last[0]=pid;ahv_activation_last[1]=(uint32_t)ar.result;
   ahv_activation_last[2]=(uint32_t)ar.patched_words;ahv_activation_last[3]=(uint32_t)ar.suspended;
   ahv_activation_last[4]=context.stage;ahv_activation_last[5]=context.error;
   ahv_activation_last[6]=event;ahv_activation_last[7]=(uint32_t)syscall_result;
   if(ar.result==AHV_ACTIVATION_PATCH_UNSAFE){panic("AppleHV activation: unverified transaction pid=%u stage=%u error=%u",pid,context.stage,context.error);for(;;)__asm__ volatile("wfi");}
   if(ar.result==AHV_ACTIVATION_PATCH_INSTALLED)++ahv_activation_installed;
   if(ar.result==AHV_ACTIVATION_PATCH_ALREADY)++ahv_activation_inherited;
   if(ar.result==AHV_ACTIVATION_PATCH_REJECTED)++ahv_activation_rejected;
   if(ar.result==AHV_ACTIVATION_PATCH_FAILED)++ahv_activation_failed;
   if(ar.result!=AHV_ACTIVATION_PATCH_ALREADY)
    kprintf("AppleHV activation: pid=%u name=%s event=%u syscall=%d result=%u words=%u suspended=%u stage=%u error=%u installed=%u inherited=%u rejected=%u failed=%u\n",pid,name,event,syscall_result,ar.result,(uint32_t)ar.patched_words,(uint32_t)ar.suspended,context.stage,context.error,ahv_activation_installed,ahv_activation_inherited,ahv_activation_rejected,ahv_activation_failed);
  } else if(++ahv_activation_not_ready<=4) {
   kprintf("AppleHV activation: pending pid=%u name=%s event=%u syscall=%d read=%u\n",pid,name,event,syscall_result,(uint32_t)activation_readable);
  }
 }
 context.stage=0;context.error=0;context.failure_stage=0;context.failure_error=0;
 int readable=!read_cb(&context,0x30095ff0u,prefix,sizeof(prefix));
 int known=readable&&(same(prefix,expected,sizeof(prefix))||(prefix[3]==0xea&&same(prefix+4,expected+4,48)));
 if(!known) {
  if(++ahv_spinlock_not_ready<=8)kprintf("AppleHV spinlock launch: pending pid=%u event=%u syscall=%d read=%u\n",pid,event,syscall_result,(uint32_t)readable);
  map_deallocate(map);task_deallocate(task);return;
 }
 AhvSpinlockVM vm={&context,suspend_cb,resume_cb,read_cb,write_cb,region_cb,allocate_cb,deallocate_cb,protect_cb,sync_cb};
 AhvSpinlockSpec spec={0x30095ff0u,0x30096000u,expected,sizeof(expected),ahv_spinlock_code,1};
 context.failure_stage=0;context.failure_error=0;
 AhvSpinlockReceipt r=ahv_spinlock_install(&vm,&spec);
 if(context.failure_stage){context.stage=context.failure_stage;context.error=context.failure_error;}
 ahv_spinlock_last[0]=pid;ahv_spinlock_last[1]=(uint32_t)(uintptr_t)task;ahv_spinlock_last[2]=(uint32_t)(uintptr_t)map;ahv_spinlock_last[3]=(uint32_t)r.result;ahv_spinlock_last[4]=r.helper;ahv_spinlock_last[5]=(uint32_t)r.suspended;ahv_spinlock_last[6]=context.stage;ahv_spinlock_last[7]=context.error;ahv_spinlock_last[8]=event;ahv_spinlock_last[9]=(uint32_t)syscall_result;
 if(r.result==AHV_SPINLOCK_UNSAFE){panic("AppleHV spinlock launch: unverified transaction pid=%u stage=%u error=%u",pid,context.stage,context.error);for(;;)__asm__ volatile("wfi");}
 if(r.result==AHV_SPINLOCK_INSTALLED)++ahv_spinlock_installed;
 if(r.result==AHV_SPINLOCK_ALREADY)++ahv_spinlock_inherited;
 if(r.result==AHV_SPINLOCK_FAILED)++ahv_spinlock_failed;
 if(r.result!=AHV_SPINLOCK_ALREADY) {
  kprintf("AppleHV spinlock launch: pid=%u name=%s event=%u syscall=%d result=%u helper=%08x suspended=%u stage=%u error=%u installed=%u inherited=%u failed=%u\n",pid,name,event,syscall_result,r.result,r.helper,(uint32_t)r.suspended,context.stage,context.error,ahv_spinlock_installed,ahv_spinlock_inherited,ahv_spinlock_failed);
 }
 map_deallocate(map);task_deallocate(task);
}
static int stock_exec(void *ctx,void *proc,void *args,void *retval) {
 (void)ctx;return CALL(int (*)(void *,void *,void *),0xc00f6fe1u)(proc,args,retval);
}
static int stock_map(void *ctx,void *proc,void *args,void *retval) {
 (void)ctx;return CALL(int (*)(void *,void *,void *),0xc011f111u)(proc,args,retval);
}
static void launch_ready(void *ctx,void *proc,enum AhvSpinlockLaunchEvent event,int result) {
 (void)ctx;process_ready(proc,(uint32_t)event,result);
}
int ahv_spinlock_exec_wrapper(void *proc,void *args,void *retval) {
 const AhvSpinlockLaunchBindings b={0,stock_exec,launch_ready,-2};
 ++ahv_spinlock_exec_calls;
 return ahv_spinlock_launch_call(&b,AHV_SPINLOCK_EXEC_RETURN,ahv_spinlock_enable,proc,args,retval);
}
int ahv_spinlock_map_wrapper(void *proc,void *args,void *retval) {
 const AhvSpinlockLaunchBindings b={0,stock_map,launch_ready,-2};
 ++ahv_spinlock_map_calls;
 return ahv_spinlock_launch_call(&b,AHV_SPINLOCK_SHARED_MAP_RETURN,ahv_spinlock_enable,proc,args,retval);
}
