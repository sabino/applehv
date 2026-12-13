/* SPDX-License-Identifier: MIT */
/* Test the real installer against one synthetic task/map, including cleanup.
 * CPU cache maintenance is replaced by a counted callback, not simulated. */
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#ifndef AHV_CAMERA_LAUNCH_EXPECTED_NAME
#define AHV_CAMERA_LAUNCH_EXPECTED_NAME "MobileSlideShow"
#endif

int ahv_camera_shared_map(void *,void *,void *);
int ahv_camera_shared_check(void *,void *,void *);
static uint8_t process[64], task, map;
static uint8_t kernel_map_object, copy_token;
static void *kernel_map = &kernel_map_object;
static _Alignas(4096) uint8_t snapshot[4096];
static uint8_t copied_page[4096];
static uint8_t text[4096], api[4], helper[4096];
static uint32_t text_prot, text_max, helper_prot, helper_max;
static unsigned refs, map_refs, suspends, resumes, allocated, deallocated, writes, syncs;
static int held, helper_live, fail_suspend, fail_allocate, fail_write, fail_cleanup;
static int original_result, bad_region, fail_cow, snapshot_live, copy_live;
static unsigned cow_overwrites;
static char log_line[256];
static jmp_buf panic_jump;
static void check_map(void *m) { assert(m==&map && held==1); }
static int original(void *p,void *args,void *ret)
{ assert(p==process && !args && !ret);return original_result; }
static void task_reference(void *t) { assert(t==&task);++refs; }
static void task_deallocate(void *t) { assert(t==&task && refs);--refs; }
static void *map_reference(void *t) { assert(t==&task);++map_refs;return &map; }
static void map_deallocate(void *m) { assert(m==&map && map_refs);--map_refs; }
static int suspend_task(void *t)
{ assert(t==&task && !held);++suspends;if(fail_suspend)return 1;held=1;return 0; }
static int resume_task(void *t) { assert(t==&task && held==1);++resumes;held=0;return 0; }
static uint8_t *memory(uint32_t a,size_t n)
{
    if(a>=0x31001000u && a-0x31001000u+n<=sizeof(text))return text+a-0x31001000u;
    if(a>=0x32002000u && a-0x32002000u+n<=sizeof(api))return api+a-0x32002000u;
    if(helper_live && a>=0x2f100000u && a-0x2f100000u+n<=sizeof(helper))return helper+a-0x2f100000u;
    return 0;
}
static int read_map(void *m,uint32_t a,void *p,size_t n)
{ check_map(m);uint8_t *v=memory(a,n);if(!v)return 1;
  if(fail_cow==2 && n==4096){fail_cow=0;return 1;}
  memcpy(p,v,n);return 0; }
static int write_map(void *m,const void *p,uint32_t a,size_t n)
{
    check_map(m);uint8_t *v=memory(a,n);if(!v)return 1;
    assert((a>=0x31001000u && a<0x31002000u?text_prot:helper_prot)&2u);
    ++writes;if(fail_write && writes==(unsigned)fail_write)return 1;
    memcpy(v,p,n);return 0;
}
static int region(void *m,uint32_t *a,uint32_t *n,uint32_t *depth,
                  uint32_t *info,uint32_t *count)
{
    check_map(m);assert(*depth==8 && *count==16);
    int h=*a==0x2f100000u;if(h && !helper_live)return 1;
    if(!h && *a!=0x31001000u)return 1;
    *n=4096;*depth=h?0:1;
    info[0]=h?helper_prot:text_prot;info[1]=h?helper_max:text_max;
    if(!h) {
        if(bad_region==1)*count=15;
        if(bad_region==2)*a+=4096;
        if(bad_region==3)*n=3;
        if(bad_region==4){info[12]=1;*depth=8;}
        if(bad_region==5)*depth=9;
        if(bad_region==6)*a=0xfffff800u;
    }
    return 0;
}
static int protect(void *m,uint32_t a,uint32_t n,int maximum,uint32_t prot)
{
    check_map(m);assert(n==4096);
    if(prot&16u)assert(!maximum && (prot&7u)==3u);
    int h=a==0x2f100000u;assert(h?helper_live:a==0x31001000u);
    uint32_t *v=h?(maximum?&helper_max:&helper_prot):(maximum?&text_max:&text_prot);
    *v=prot&7u;return 0;
}
static int allocate_helper(void *m,uint32_t *a,uint32_t n,int flags)
{
    check_map(m);assert(*a==0x2f100000u && n==4096 && !flags);++allocated;
    if(fail_allocate || helper_live)return 1;
    helper_live=1;helper_prot=helper_max=3;return 0;
}
static int deallocate_helper(void *m,uint32_t a,uint32_t n)
{
    check_map(m);assert(a==0x2f100000u && n==4096 && helper_live);++deallocated;
    if(fail_cleanup)return 1;
    helper_live=0;return 0;
}
static void *allocate_snapshot(size_t n,size_t alignment)
{
    assert(held && n==4096 && alignment==4096 && !snapshot_live);
    if(fail_cow==1){fail_cow=0;return 0;}
    snapshot_live=1;return snapshot;
}
static void free_snapshot(void *p,size_t n)
{ assert(held && p==snapshot && n==4096 && snapshot_live);snapshot_live=0; }
static int copyin_page(void *m,uintptr_t a,size_t n,int destroy,void **out)
{
    assert(held && m==kernel_map && a==(uintptr_t)snapshot && n==4096 && !destroy);
    assert(snapshot_live && !copy_live);
    if(fail_cow==3){fail_cow=0;return 7;}
    memcpy(copied_page,snapshot,n);copy_live=1;*out=&copy_token;return 0;
}
static int overwrite_page(void *m,uint32_t a,void *copy,int interruptible)
{
    check_map(m);assert(a==0x31001000u && copy==&copy_token && !interruptible && copy_live);
    assert(text_prot==3);
    ++cow_overwrites;
    if(fail_cow==4){fail_cow=0;return 7;}
    memcpy(text,copied_page,sizeof(text));copy_live=0;
    if(fail_cow==5 || fail_cow==6){text[128]^=1;if(fail_cow==5)fail_cow=0;}
    return 0;
}
static void discard_page(void *copy)
{ assert(held && copy==&copy_token && copy_live);copy_live=0; }
static void kprintf(const char *format,...)
{ va_list args;va_start(args,format);vsnprintf(log_line,sizeof(log_line),format,args);va_end(args); }
static void panic_fn(const char *format,...)
{ assert(strstr(format,"unsafe"));assert(held==1);longjmp(panic_jump,1); }
void (*ahv_camera_launch_test_symbol(const char *name))(void)
{
#define SYMBOL(s,f) if(!strcmp(name,s))return (void (*)(void))(f)
    SYMBOL("SHARED_MAP",original);SYMBOL("SHARED_CHECK",original);
    SYMBOL("TASK_REFERENCE",task_reference);SYMBOL("TASK_DEALLOCATE",task_deallocate);
    SYMBOL("TASK_MAP_REFERENCE",map_reference);SYMBOL("MAP_DEALLOCATE",map_deallocate);
    SYMBOL("TASK_SUSPEND",suspend_task);SYMBOL("TASK_RESUME",resume_task);
    SYMBOL("COPYINMAP",read_map);SYMBOL("WRITE_USER",write_map);SYMBOL("VM_REGION_RECURSE",region);
    SYMBOL("VM_PROTECT",protect);SYMBOL("VM_ALLOCATE",allocate_helper);
    SYMBOL("IOMALLOC_ALIGNED",allocate_snapshot);SYMBOL("IOFREE_ALIGNED",free_snapshot);
    SYMBOL("VM_MAP_COPYIN",copyin_page);SYMBOL("VM_MAP_COPY_OVERWRITE",overwrite_page);
    SYMBOL("VM_MAP_COPY_DISCARD",discard_page);
    SYMBOL("VM_DEALLOCATE",deallocate_helper);SYMBOL("KPRINTF",kprintf);SYMBOL("PANIC",panic_fn);
    assert(!"unknown kernel callback");return 0;
#undef SYMBOL
}
int ahv_camera_launch_test_sync(void *m,uint32_t a,size_t n)
{ check_map(m);assert(n>0 && memory(a,n));++syncs;return 0; }
void *ahv_camera_launch_test_kernel_map(void) { assert(held);return kernel_map; }
static void reset(const char *name)
{
    memset(process,0,sizeof(process));strcpy((char *)process+32,name);
    void *t=&task;memcpy(process+16,&t,sizeof(t));uint32_t pid=42;memcpy(process+8,&pid,4);
    for(size_t i=0;i<sizeof(text);i+=4){text[i]=0x44;text[i+1]=0x33;text[i+2]=0x22;text[i+3]=0x11;}
    api[0]=0x55;api[1]=0xaa;api[2]=0x55;api[3]=0xaa;
    memset(helper,0,sizeof(helper));text_prot=text_max=5;helper_prot=helper_max=0;
    refs=map_refs=suspends=resumes=allocated=deallocated=writes=syncs=0;
    held=helper_live=fail_suspend=fail_allocate=fail_write=fail_cleanup=original_result=bad_region=0;
    fail_cow=snapshot_live=copy_live=0;cow_overwrites=0;
    log_line[0]=0;
}
static void clean(void) { assert(!held && !refs && !map_refs && !snapshot_live && !copy_live && suspends==resumes); }
static void original_words(void) { assert(text[0]==0x44 && text[4]==0x44 && text_prot==5 && text_max==5); }
int main(void)
{
    reset("SpringBoard");assert(!ahv_camera_shared_map(process,0,0));clean();assert(!allocated && !suspends);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME "X");assert(!ahv_camera_shared_check(process,0,0));clean();assert(!suspends);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);original_result=9;assert(ahv_camera_shared_map(process,0,0)==9);clean();assert(!suspends);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);api[2]^=1;assert(!ahv_camera_shared_map(process,0,0));clean();assert(!allocated && !writes);original_words();
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_allocate=1;assert(!ahv_camera_shared_check(process,0,0));clean();assert(allocated==1 && !writes);original_words();
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);assert(!ahv_camera_shared_map(process,0,0));clean();
    assert(helper_live && helper_prot==5 && helper_max==5 && text_prot==5 && text_max==5);
    assert(text[0]==0x88 && text[4]==0xcc && allocated==1 && writes==3 && syncs==3);
    assert(cow_overwrites==1);
    for(unsigned i=8;i<sizeof(text);++i)assert(text[i]==(uint8_t)(0x11223344u>>((i%4)*8)));
    unsigned saved_writes=writes;assert(!ahv_camera_shared_check(process,0,0));clean();assert(writes==saved_writes && allocated==1);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_write=3;assert(!ahv_camera_shared_map(process,0,0));clean();
    assert(!helper_live && deallocated==1);original_words();
    for(int invalid=1;invalid<=6;++invalid) {
        reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);bad_region=invalid;
        assert(!ahv_camera_shared_check(process,0,0));clean();
        assert(!helper_live && deallocated==1 && writes==1 && strstr(log_line,"result=4"));
        original_words();
    }
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);text_prot=1;text_max=7;
    assert(!ahv_camera_shared_check(process,0,0));clean();
    assert(!helper_live && deallocated==1 && writes==1 && text[0]==0x44 && text[4]==0x44);
    assert(text_prot==1 && text_max==7 && strstr(log_line,"result=4"));
    for(int fault=1;fault<=5;++fault) {
        reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_cow=fault;
        assert(!ahv_camera_shared_check(process,0,0));clean();
        assert(!helper_live && deallocated==1 && writes==1 && strstr(log_line,"result=4"));
        original_words();
        for(unsigned i=0;i<sizeof(text);++i)assert(text[i]==(uint8_t)(0x11223344u>>((i%4)*8)));
    }
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_suspend=1;assert(!ahv_camera_shared_map(process,0,0));
    assert(!held && !refs && !map_refs && suspends==1 && !resumes && !allocated);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);uint32_t partial=0x55667788u;memcpy(text,&partial,4);
    if(!setjmp(panic_jump)){ahv_camera_shared_map(process,0,0);assert(!"mixed words resumed");}
    assert(held==1 && !resumes && !writes && !allocated);
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_write=1;fail_cleanup=1;
    if(!setjmp(panic_jump)){ahv_camera_shared_map(process,0,0);assert(!"unverified helper cleanup resumed");}
    assert(held==1 && !resumes && deallocated==1);original_words();
    reset(AHV_CAMERA_LAUNCH_EXPECTED_NAME);fail_cow=6;
    if(!setjmp(panic_jump)){ahv_camera_shared_map(process,0,0);assert(!"unverified page cleanup resumed");}
    assert(held==1 && !resumes && cow_overwrites==2 && writes==1);
    return 0;
}
