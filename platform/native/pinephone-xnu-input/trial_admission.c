/* SPDX-License-Identifier: MIT */
/* Original retained trial parent. Numeric firmware evidence is documented
 * separately; no Apple text patch, synchronous join or lifetime release. */
#include "trial_admission.h"
#include <stddef.h>
#define CANCEL 0xc002afa9u
#define RETAIN 0xc015a64du
#define TAGGED_RETAIN 0xc015a99du
#define INTERRUPT 0xc0069649u
#define BUTTON_TABLE 0xc065ad80u
static const struct {uint32_t address,bytes,crc;} guards[]={
    {0xc002aad0,32,0x064584dc},{0xc002ae38,136,0x7c9c3c58},
    {0xc002afa8,72,0x036067cf},{0xc015a64c,32,0xe2b7eea5},
    {0xc015a99c,96,0x6f688602},{0xc0069648,56,0x41d70e4c}
};
static AhvInputTrialReport r={.abi_version=1,.bytes=sizeof(r)};
static void *service,*call;
#ifdef AHV_INPUT_TRIAL_HOST_TEST
extern uint32_t ahv_input_trial_test_psr(void);
extern uint32_t ahv_input_trial_test_cpu(void);
extern uint32_t ahv_input_trial_test_enter(void);
extern void ahv_input_trial_test_leave(uint32_t);
extern uint32_t ahv_input_trial_test_crc(uint32_t,uint32_t);
extern uintptr_t ahv_input_trial_test_word(void *,uint32_t);
extern int ahv_input_trial_test_interrupt(void);
extern void ahv_input_trial_test_retain(void *);
extern int ahv_input_trial_test_cancel(void *);
#else
#if !defined(AHV_INPUT_TRIAL_ADMISSION) || AHV_INPUT_ALLOCATE_CALL != 0xc002aad1u || AHV_INPUT_ENTER_DELAYED != 0xc002ae39u || AHV_INPUT_BUTTON_VTABLE != BUTTON_TABLE
#error This retained parent requires the explicitly selected exact 7E18 input ABI
#endif
static uint32_t ahv_input_trial_test_psr(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v;}
static uint32_t ahv_input_trial_test_cpu(void)
{uint32_t v;__asm__ volatile("mrc p15,0,%0,c0,c0,5":"=r"(v));return v;}
static uint32_t ahv_input_trial_test_enter(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr\n cpsid i":"=r"(v)::"memory");return v;}
static void ahv_input_trial_test_leave(uint32_t v)
{__asm__ volatile("dsb sy\n msr cpsr_c,%0"::"r"(v):"memory");}
static uint32_t ahv_input_trial_test_crc(uint32_t a,uint32_t n)
{
    const volatile uint8_t *p=(const volatile uint8_t *)(uintptr_t)a;uint32_t v=~0u;
    while(n--){v^=*p++;for(unsigned b=0;b<8;++b)v=(v>>1)^((0u-(v&1u))&0xedb88320u);}
    return ~v;
}
static uintptr_t ahv_input_trial_test_word(void *p,uint32_t offset)
{return *(const volatile uint32_t *)((uintptr_t)p+offset);}
static int ahv_input_trial_test_interrupt(void)
{return ((int (*)(void))(uintptr_t)INTERRUPT)();}
static void ahv_input_trial_test_retain(void *p)
{((void (*)(void *))(uintptr_t)RETAIN)(p);}
static int ahv_input_trial_test_cancel(void *p)
{return ((int (*)(void *))(uintptr_t)CANCEL)(p);}
#endif
static int equal(const char *a,const char *b)
{if(!a || !b)return 0;while(*a && *a==*b){++a;++b;}return *a==*b;}
static int pointer(uintptr_t p,uint32_t n)
{return !(p&3u) && p>=0xc0000000u && p<=0xe0000000u-n;}
static int cpu0(void)
{return !(ahv_input_trial_test_cpu()&0xffffffu);}
static int normal(void)
{
    uint32_t psr=ahv_input_trial_test_psr();
    return cpu0() && r.guards_valid && !(psr&0x80u) && (psr&31u)==0x13u &&
        !ahv_input_trial_test_interrupt();
}
static int failed(int rc)
{
    if(cpu0()) {uint32_t t=ahv_input_trial_test_enter();r.closing=1;
        if(!r.admission_error)r.admission_error=rc;
        ahv_input_trial_test_leave(t);}
    return rc;
}
static int fingerprints(void)
{
    for(unsigned i=0;i<sizeof(guards)/sizeof(guards[0]);++i)
        if(ahv_input_trial_test_crc(guards[i].address,guards[i].bytes)!=guards[i].crc)return 0;
    return ahv_input_trial_test_word((void *)(uintptr_t)BUTTON_TABLE,0x10)==RETAIN &&
        ahv_input_trial_test_word((void *)(uintptr_t)BUTTON_TABLE,0x24)==TAGGED_RETAIN;
}
static int admit(int ready)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    uint32_t t=ahv_input_trial_test_enter();int rc=0;
    if(r.closing){if(r.denied!=UINT32_MAX)++r.denied;rc=AHV_INPUT_TRIAL_CLOSED;}
    else if(ready && r.ready_busy)rc=AHV_INPUT_TRIAL_BUSY;
    else if(r.active==UINT32_MAX || r.admitted==UINT32_MAX) {
        r.closing=1;r.admission_error=rc=AHV_INPUT_TRIAL_STATE;
    } else {++r.active;++r.admitted;if(ready)r.ready_busy=1;}
    ahv_input_trial_test_leave(t);return rc;
}
int ahv_input_trial_ready_enter(const char *build,const char *sha,void *self)
{
    if(!equal(build,"7E18") || !equal(sha,AHV_INPUT_TRIAL_ORIGINAL_SHA256))
        return failed(AHV_INPUT_TRIAL_ARGUMENT);
    /* CPU/CPSR before immutable reads; actual stack predicate only after its
     * original code guard. No service dereference until admission succeeds. */
    uint32_t psr=ahv_input_trial_test_psr();
    if(!cpu0() || (psr&0x80u) || (psr&31u)!=0x13u)return failed(AHV_INPUT_TRIAL_CONTEXT);
    if(!r.guards_valid) {
        if(!fingerprints())return failed(AHV_INPUT_TRIAL_GUARD);
        uint32_t t=ahv_input_trial_test_enter();r.guards_valid=1;ahv_input_trial_test_leave(t);
    }
    int rc=admit(1);if(rc)return rc;
    if(!pointer((uintptr_t)self,8) || ahv_input_trial_test_word(self,0)!=BUTTON_TABLE ||
       ahv_input_trial_test_word((void *)(uintptr_t)BUTTON_TABLE,0x10)!=RETAIN ||
       ahv_input_trial_test_word((void *)(uintptr_t)BUTTON_TABLE,0x24)!=TAGGED_RETAIN ||
       (service && service!=self)) {
        failed(AHV_INPUT_TRIAL_GUARD);(void)ahv_input_trial_ready_leave();return AHV_INPUT_TRIAL_GUARD;
    }
    if(!service) {
        /* Retain exactly once while counted and IRQ-enabled. A racing close
         * remains BUSY. Even a later failure never releases this reference. */
        ahv_input_trial_test_retain(self);
        uint32_t t=ahv_input_trial_test_enter();service=self;r.retained_service=1;
        ahv_input_trial_test_leave(t);
    }
    return 0;
}
int ahv_input_trial_callback_enter(void)
{
    int rc=admit(0);if(rc)return rc;
    if(!r.retained_service || !r.owned_call) {
        failed(AHV_INPUT_TRIAL_STATE);(void)ahv_input_trial_leave();return AHV_INPUT_TRIAL_STATE;
    }
    return 0;
}
int ahv_input_trial_call_owned(void *p,uintptr_t callback)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    if(!r.active || !r.ready_busy || !r.retained_service || call ||
       !pointer((uintptr_t)p,32) || !pointer(callback,4) ||
       ahv_input_trial_test_word(p,8) || ahv_input_trial_test_word(p,0xc)!=callback ||
       ahv_input_trial_test_word(p,0x10))
        return failed(AHV_INPUT_TRIAL_GUARD);
    uint32_t t=ahv_input_trial_test_enter();call=p;r.owned_call=1;ahv_input_trial_test_leave(t);
    return 0;
}
int ahv_input_trial_may_rearm(void)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    uint32_t t=ahv_input_trial_test_enter();int rc=0;
    if(r.closing)rc=AHV_INPUT_TRIAL_CLOSED;
    else if(!r.active || !r.owned_call || r.rearms==UINT32_MAX) {
        r.closing=1;r.admission_error=rc=AHV_INPUT_TRIAL_STATE;
    } else ++r.rearms;
    ahv_input_trial_test_leave(t);return rc;
}
static int leave(int ready)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    uint32_t t=ahv_input_trial_test_enter();int rc=0;
    if(!r.active || (ready && !r.ready_busy) || (!ready && r.active<=r.ready_busy)) {
        r.closing=1;r.admission_error=rc=AHV_INPUT_TRIAL_STATE;
    } else {--r.active;if(ready)r.ready_busy=0;}
    ahv_input_trial_test_leave(t);return rc;
}
int ahv_input_trial_leave(void) {return leave(0);}
int ahv_input_trial_ready_leave(void) {return leave(1);}
void ahv_input_trial_operation_result(int rc)
{
    if(!rc)return;
    if(!normal()){(void)failed(AHV_INPUT_TRIAL_CONTEXT);return;}
    uint32_t t=ahv_input_trial_test_enter();r.closing=1;
    if(!r.operation_error)r.operation_error=rc;
    ahv_input_trial_test_leave(t);
}
void ahv_input_trial_poll_result(int rc)
{
    if(!normal()){(void)failed(AHV_INPUT_TRIAL_CONTEXT);return;}
    uint32_t t=ahv_input_trial_test_enter();r.last_poll_result=rc;ahv_input_trial_test_leave(t);
    if(rc && rc!=-3 && rc!=-22)ahv_input_trial_operation_result(rc);
}
int ahv_input_trial_close(void)
{
    if(!cpu0())return AHV_INPUT_TRIAL_CONTEXT;
    uint32_t t=ahv_input_trial_test_enter();r.closing=1;int active=r.active!=0;
    ahv_input_trial_test_leave(t);
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    if(active)return AHV_INPUT_TRIAL_BUSY; /* No spin, sleep or self-join. */
    if(!r.retained_service || !r.owned_call || !fingerprints())return failed(AHV_INPUT_TRIAL_GUARD);
    if(r.cancels==UINT32_MAX)return failed(AHV_INPUT_TRIAL_STATE);
    int member=ahv_input_trial_test_cancel(call);
    if(member!=0 && member!=1)return failed(AHV_INPUT_TRIAL_STATE);
    t=ahv_input_trial_test_enter();r.last_cancel_membership=(uint32_t)member;
    ++r.cancels;r.quiescent=1;ahv_input_trial_test_leave(t);return 0;
}
int ahv_input_trial_cleanup_record(int cleanup,int clean)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    uint32_t t=ahv_input_trial_test_enter();int rc=cleanup;
    if(!r.closing || r.active || !r.quiescent)rc=AHV_INPUT_TRIAL_BUSY;
    else if(!rc && clean)rc=clean;
    r.cleanup_error=rc;r.cleanup_clean=rc==0;ahv_input_trial_test_leave(t);return rc;
}
int ahv_input_trial_halt_ready(void)
{
    if(!normal())return failed(AHV_INPUT_TRIAL_CONTEXT);
    uint32_t t=ahv_input_trial_test_enter();int rc=
        r.closing && !r.active && r.quiescent && r.cleanup_clean && !r.cleanup_error &&
        !r.admission_error && r.retained_service && r.owned_call?0:AHV_INPUT_TRIAL_BUSY;
    ahv_input_trial_test_leave(t);return rc;
}
int ahv_input_trial_report(AhvInputTrialReport *out)
{
    if(!out)return AHV_INPUT_TRIAL_ARGUMENT;
    if(!cpu0())return AHV_INPUT_TRIAL_CONTEXT;
    uint32_t t=ahv_input_trial_test_enter();
    const volatile uint32_t *src=(const volatile uint32_t *)&r;
    volatile uint32_t *dst=(volatile uint32_t *)out;
    for(unsigned i=0;i<sizeof(r)/sizeof(uint32_t);++i)dst[i]=src[i];
    ahv_input_trial_test_leave(t);return 0;
}
