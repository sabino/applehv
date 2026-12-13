/* SPDX-License-Identifier: MIT */
/* Original register/refusal fixture; no physical watchdog or kernel calls. */
#include "diagnostic_recovery.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static const char *scenario;
static uintptr_t page=UINT32_C(0xe03f7c00),published=UINT32_C(0xe03f7c00);
static unsigned expired,masked,barriers,writes,irq_calls,restores,admissions,pets=123;
static uint32_t regs[48];
static unsigned sticky_writes,pointer_writes,reentries;
int ahv_recovery_test_admit(void)
{++admissions;return strcmp(scenario,"admit-refuse")!=0;}
unsigned ahv_recovery_test_irq(unsigned enabled)
{
    ++irq_calls;
    if(!enabled) {masked=1;return strcmp(scenario,"irq-masked")!=0;}
    assert(masked);++restores;
    if(!strcmp(scenario,"republish")) {
        published=page;
        /* Future publication cannot bypass the independently sticky expiry. */
        if(!expired && published)++pets;
    }
    masked=0;return 0;
}
uintptr_t ahv_recovery_test_page(void){return published;}
uintptr_t ahv_recovery_test_state_page(void)
{return !strcmp(scenario,"state-mismatch")?page+4:page;}
unsigned ahv_recovery_test_ready(void){return strcmp(scenario,"not-ready")!=0;}
unsigned ahv_recovery_test_expired(void){return expired;}
unsigned ahv_recovery_test_pets(void)
{return pets+(!strcmp(scenario,"pets-conflict") && writes?1:0);}
void ahv_recovery_test_expire(void)
{assert(masked && !writes);++sticky_writes;if(strcmp(scenario,"expire-refuse"))expired=1;}
void ahv_recovery_test_clear(void)
{assert(masked && sticky_writes && !writes);++pointer_writes;if(strcmp(scenario,"clear-refuse"))published=0;}
void ahv_recovery_test_barrier(void){assert(masked);++barriers;}
uint32_t ahv_recovery_test_read(uintptr_t address,unsigned reg)
{
    assert(masked && address==page && (reg==0xb4 || reg==0xb8));
    if(!strcmp(scenario,"reentry") && !reentries++)assert(ahv_diagnostic_recovery_prepare()==AHV_DIAGNOSTIC_RECOVERY_BUSY);
    uint32_t value=regs[reg/4];
    if(writes && reg==0xb4 && !strcmp(scenario,"cfg-readback"))value^=1;
    if(writes && reg==0xb8 && !strcmp(scenario,"mode-readback"))value^=0x10;
    return value;
}
void ahv_recovery_test_write(uintptr_t address,unsigned reg,uint32_t value)
{
    assert(masked && address==page && expired==1 && !published && barriers>=1);
    assert(reg==0xb4 || reg==0xb8 || reg==0xb0);
    if(writes==0)assert(reg==0xb4);
    else if(writes==1)assert(reg==0xb8);
    else assert(writes==2 && reg==0xb0 && value==0x14af);
    regs[reg/4]=value;++writes;
}
int main(int argc,char **argv)
{
    assert(argc==2);scenario=argv[1];
    regs[0xb4/4]=0x101;regs[0xb8/4]=0xb9; /* Preserve unowned bits. */
    if(!strcmp(scenario,"bad-page"))published=page=0xe03f7c04;
    if(!strcmp(scenario,"no-page"))published=0;
    if(!strcmp(scenario,"cfg-conflict"))regs[0xb4/4]=2;
    if(!strcmp(scenario,"short-reset"))regs[0xb8/4]=0x21;
    if(!strcmp(scenario,"already-expired"))expired=1;
    int rc=ahv_diagnostic_recovery_prepare();
    const AhvDiagnosticRecoveryReport *r=ahv_diagnostic_recovery_report();
    assert(r && r->abi==1 && r->bytes==sizeof(*r));
#if defined(AHV_USB_DIAGNOSTIC_RECOVERY) && AHV_USB_DIAGNOSTIC_RECOVERY == 1
    assert(r->attempted && r->complete && r->error==rc &&
           masked==(!strcmp(scenario,"irq-masked")));
    if(!strcmp(scenario,"admit-refuse")) {
        assert(rc==AHV_DIAGNOSTIC_RECOVERY_NOT_READY && !r->guards_valid && !irq_calls);
    } else if(!strcmp(scenario,"irq-masked") || !strcmp(scenario,"not-ready") ||
              !strcmp(scenario,"state-mismatch") || !strcmp(scenario,"bad-page") || !strcmp(scenario,"no-page")) {
        assert(rc==AHV_DIAGNOSTIC_RECOVERY_NOT_READY && !writes && !sticky_writes && !pointer_writes);
        assert(irq_calls==2);
    } else if(!strcmp(scenario,"cfg-conflict") || !strcmp(scenario,"short-reset")) {
        assert(rc==AHV_DIAGNOSTIC_RECOVERY_CONFLICT && !writes && !sticky_writes && !pointer_writes);
    } else if(!strcmp(scenario,"expire-refuse") || !strcmp(scenario,"clear-refuse")) {
        assert(rc==AHV_DIAGNOSTIC_RECOVERY_READBACK && !writes && r->inhibit_issued && !r->armed);
        assert(sticky_writes==1 && pointer_writes==1);
    } else if(!strcmp(scenario,"cfg-readback") || !strcmp(scenario,"mode-readback") || !strcmp(scenario,"pets-conflict")) {
        assert(rc==AHV_DIAGNOSTIC_RECOVERY_READBACK && r->inhibited && r->reload_issued && !r->armed);
        assert(writes==3 && expired==1 && !published);
    } else {
        assert(!rc && r->armed && r->inhibited && r->reload_issued && writes==3);
        assert(regs[0xb4/4]==0x101 && regs[0xb8/4]==0xb9 && regs[0xb0/4]==0x14af);
        assert(expired==1 && (!published || !strcmp(scenario,"republish")) && pets==123);
    }
    unsigned old_writes=writes,old_irqs=irq_calls,old_admit=admissions;
    assert(ahv_diagnostic_recovery_prepare()==AHV_DIAGNOSTIC_RECOVERY_ALREADY);
    assert(writes==old_writes && irq_calls==old_irqs && admissions==old_admit);
#else
    assert(rc==AHV_DIAGNOSTIC_RECOVERY_DISABLED && !r->attempted && !r->armed && !writes && !irq_calls && !admissions);
#endif
    puts("SYNTHETIC_DIAGNOSTIC_RECOVERY_PASS");return 0;
}
