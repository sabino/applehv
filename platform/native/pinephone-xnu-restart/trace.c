/* SPDX-License-Identifier: MIT */
/* Original call-boundary trace. Every wrapper invokes its real stock callee
 * with the same four register arguments and returns its actual r0. No stock
 * shutdown stage, signing check, clock or filesystem operation is replaced. */
#include <stdint.h>
#include "restart_abi.h"
#include "../pinephone-xnu-a53-lifecycle/reset_watchdog.h"
typedef uint32_t (*Call)(uint32_t,uint32_t,uint32_t,uint32_t);
typedef void (*Print)(const char *,...);
static uint32_t sequence;
static uint32_t delays;
#ifdef AHV_RESTART_NATIVE_TRACE
static uintptr_t reset_watchdog;
static uint32_t native_drained;
#ifdef AHV_RESTART_NORMAL_SELECTOR
static volatile uint32_t *selector_record;
#endif
int ahv_restart_prepare_watchdog(void)
{
    uintptr_t base=((uintptr_t (*)(uintptr_t,uint32_t))(uintptr_t)AHV_RESTART_MAP_IO)(
        0x01c20000u,4096);
    if(!base || (base&4095u) || base>UINTPTR_MAX-4096u)return -3;
    uintptr_t end=((uintptr_t (*)(uintptr_t,uintptr_t,uintptr_t,uint32_t))
        (uintptr_t)AHV_RESTART_MAP_DEVICE)(base,0x01c20000u,0x01c21000u,3);
    if(end!=base+4096u)return -3;
#ifdef AHV_RESTART_NORMAL_SELECTOR
    uintptr_t rtc=((uintptr_t (*)(uintptr_t,uint32_t))(uintptr_t)AHV_RESTART_MAP_IO)(
        0x01f00000u,4096);
    if(!rtc || (rtc&4095u) || rtc>UINTPTR_MAX-4096u)return -3;
    end=((uintptr_t (*)(uintptr_t,uintptr_t,uintptr_t,uint32_t))
        (uintptr_t)AHV_RESTART_MAP_DEVICE)(rtc,0x01f00000u,0x01f01000u,3);
    if(end!=rtc+4096u)return -3;
    selector_record=(volatile uint32_t *)(rtc+0x100u);
#endif
    reset_watchdog=base+0xc00u;
    ((Print)(uintptr_t)AHV_RESTART_LOG)(
        "AHV_RESTART_NET prepared=%08x armed=0 runtime_watchdog=0\n",(uint32_t)reset_watchdog);
    return 0;
}
#endif
static void mark(const char *name,uint32_t edge,uint32_t a,uint32_t b)
{
    uint32_t psr;
#ifdef AHV_RESTART_HOST_TEST
    psr=0;
#else
    __asm__ volatile("mrs %0,cpsr":"=r"(psr));
#endif
    uint32_t thread=((uint32_t (*)(void))(uintptr_t)AHV_RESTART_CURRENT_THREAD)();
    ((Print)(uintptr_t)AHV_RESTART_LOG)(
        "AHV_RESTART stage=%s edge=%u seq=%u thread=%08x irq=%02x mode=%02x a=%08x b=%08x\n",
        name,edge,++sequence,thread,psr&0xc0u,psr&0x1fu,a,b);
#ifdef AHV_RESTART_NATIVE_TRACE
    if(edge==0 && name[0]=='p' && name[1]=='e' && name[2]=='_') {
        const volatile uint32_t *state=(const volatile uint32_t *)(uintptr_t)AHV_RESTART_NATIVE_STATE;
        ((Print)(uintptr_t)AHV_RESTART_LOG)(
            "AHV_RESTART_NATIVE ready=%08x last=%d attempts=%u drain_fail=%u reset_return=%u final=%d/%u\n",
            state[0],(int32_t)state[1],state[19],state[20],state[21],
            (int32_t)state[0x138/4],state[0x13c/4]);
    }
#endif
}
#define WRAP(name,callee) \
uint32_t ahv_restart_##name(uint32_t a,uint32_t b,uint32_t c,uint32_t d) \
{ \
    mark(#name,0,a,b); \
    uint32_t result=((Call)(uintptr_t)(callee))(a,b,c,d); \
    mark(#name,1,result,0); \
    return result; \
}
AHV_RESTART_WRAPPERS

#ifdef AHV_RESTART_NATIVE_TRACE
uint32_t ahv_restart_native_drain(uint32_t a,uint32_t b,uint32_t c,uint32_t d)
{
    mark("native_drain",0,a,b);
    uint32_t result=((Call)(uintptr_t)AHV_RESTART_NATIVE_STORAGE_DRAIN)(a,b,c,d);
    native_drained=result==0;
    mark("native_drain",1,result,0);
    return result;
}
void ahv_restart_native_request(uint32_t context,uint32_t watchdog_va)
{
    if(!native_drained || !reset_watchdog) {
        mark("native_request_rejected",1,native_drained,(uint32_t)reset_watchdog);return;
    }
    int rc=ahv_a64_reset_watchdog_arm(reset_watchdog);
    if(rc) {mark("native_watchdog_failed",1,(uint32_t)rc,0);return;}
#ifdef AHV_RESTART_NORMAL_SELECTOR
    /* Only after authoritative storage drain and verified fallback arming.
     * Do not overwrite a different owner-selected record. Recovery trials
     * omit this operation and retain their explicit F record. */
    uint32_t previous=*selector_record;
    if(previous==0x5ab946a5u) {
        *selector_record=0;
#ifndef AHV_RESTART_HOST_TEST
        __asm__ volatile("dsb sy" ::: "memory");
#endif
    }
    ((Print)(uintptr_t)AHV_RESTART_LOG)(
        "AHV_RESTART_SELECTOR before=%08x after=%08x\n",previous,*selector_record);
#endif
    mark("native_request",0,context,watchdog_va);
    uint32_t sctlr=0,ttbcr=0,ttbr0=0,ttbr1=0,mpidr=0;
#ifndef AHV_RESTART_HOST_TEST
    __asm__ volatile("mrc p15,0,%0,c1,c0,0":"=r"(sctlr));
    __asm__ volatile("mrc p15,0,%0,c2,c0,2":"=r"(ttbcr));
    __asm__ volatile("mrc p15,0,%0,c2,c0,0":"=r"(ttbr0));
    __asm__ volatile("mrc p15,0,%0,c2,c0,1":"=r"(ttbr1));
    __asm__ volatile("mrc p15,0,%0,c0,c0,5":"=r"(mpidr));
#endif
    ((Print)(uintptr_t)AHV_RESTART_LOG)(
        "AHV_RESTART_NET armed=1 drain=0 timeout_ms=2000 va=%08x sctlr=%08x ttbcr=%08x ttbr=%08x/%08x mpidr=%08x\n",
        (uint32_t)reset_watchdog,sctlr,ttbcr,ttbr0,ttbr1,mpidr);
    ((Call)(uintptr_t)AHV_RESTART_NATIVE_HVC_RESET)((uint32_t)reset_watchdog,0,0,0);
    mark("native_request",1,0,0);
}
#endif

uint32_t ahv_restart_delay(uint32_t a,uint32_t b,uint32_t c,uint32_t d)
{
    uint32_t count=++delays;
    int trace=count==1u || count%50u==0u;
    if(trace) mark("delay",0,a,b);
    uint32_t result=((Call)(uintptr_t)AHV_RESTART_DELAY)(a,b,c,d);
    if(trace) mark("delay",1,result,count);
    return result;
}

int ahv_restart_request(void)
{
    mark("request",0,1,0);
#ifdef AHV_RESTART_NATIVE_TRACE
    int prepared=ahv_restart_prepare_watchdog();if(prepared)return prepared;
#endif
#ifdef AHV_RESTART_KERNEL_BOOT_REPRO
    ((void (*)(uint32_t,uint32_t,uint32_t))(uintptr_t)AHV_RESTART_BOOT)(1,0,0);
    mark("request",1,0,0);
    return -1;
#else
    /* BSD boot itself signals init. Calling it from a kernel worker races
     * init's own boot and allows that second caller to skip waittime's sync
     * and unmount block. Request init's stock shutdown instead; one BSD caller
     * owns process termination, sync/unmount and final machine reset. */
    uint32_t init=((Call)(uintptr_t)AHV_RESTART_PROC_FIND)(1,0,0,0);
    if(!init) {mark("request_no_init",1,0,0);return -2;}
    ((Call)(uintptr_t)AHV_RESTART_PSIGNAL)(init,15,0,0);
    ((Call)(uintptr_t)AHV_RESTART_PROC_RELE)(init,0,0,0);
    mark("request_init",1,init,15);
    return 0;
#endif
}
