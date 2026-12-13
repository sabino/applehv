/* SPDX-License-Identifier: MIT */
#include "diagnostic_recovery.h"
#if defined(AHV_USB_DIAGNOSTIC_RECOVERY) && AHV_USB_DIAGNOSTIC_RECOVERY != 0 && AHV_USB_DIAGNOSTIC_RECOVERY != 1
#error AHV_USB_DIAGNOSTIC_RECOVERY must be absent, zero or one
#endif
static AhvDiagnosticRecoveryReport report={.abi=1,.bytes=sizeof(report)};
#if defined(AHV_USB_DIAGNOSTIC_RECOVERY) && AHV_USB_DIAGNOSTIC_RECOVERY == 1
#include "recovery_abi.h"
static uint32_t state;
int ahv_diagnostic_recovery_prepare(void)
{
    uint32_t expected=0;
    if(!__atomic_compare_exchange_n(&state,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return expected==1?AHV_DIAGNOSTIC_RECOVERY_BUSY:AHV_DIAGNOSTIC_RECOVERY_ALREADY;
    report.attempted=1;report.error=AHV_DIAGNOSTIC_RECOVERY_NOT_READY;
    if(!AHV_DIAG_RECOVERY_ADMIT())goto done;
    report.guards_valid=1;
    unsigned irq=AHV_DIAG_RECOVERY_IRQ(0);
    report.irq_before=irq;
    if(irq!=1)goto restore;
    uintptr_t page=(uintptr_t)AHV_DIAG_RECOVERY_PET_PAGE();
    report.page=report.published_before=(uint32_t)page;
    report.expired_before=AHV_DIAG_RECOVERY_EXPIRED();
    report.pets_before=AHV_DIAG_RECOVERY_PETS();
    if(!page || (page&0xfffu)!=0xc00u || page>UINT32_MAX-0xbbu ||
       !AHV_DIAG_RECOVERY_READY() || page!=(uintptr_t)AHV_DIAG_RECOVERY_STATE_PAGE())goto restore;
    report.cfg_before=AHV_DIAG_RECOVERY_READ(page,0xb4);
    report.mode_before=AHV_DIAG_RECOVERY_READ(page,0xb8);
    /* Do not lengthen a different owner's mode, especially a final2s reset. */
    if((report.cfg_before&3u)!=1u || (report.mode_before&0xf1u)!=0xb1u) {
        report.error=AHV_DIAGNOSTIC_RECOVERY_CONFLICT;goto restore;
    }
    /* The generated ISR guard proves it tests this sticky deadline byte
     * before reading the published page. This also prevents a future timer
     * publication from restoring reload eligibility on the same boot. */
    report.inhibit_issued=1;
    AHV_DIAG_RECOVERY_SET_EXPIRED();
    AHV_DIAG_RECOVERY_CLEAR_PET();
    AHV_DIAG_RECOVERY_BARRIER();
    report.published_after=(uint32_t)(uintptr_t)AHV_DIAG_RECOVERY_PET_PAGE();
    report.expired_after=AHV_DIAG_RECOVERY_EXPIRED();
    if(report.published_after || report.expired_after!=1) {
        report.error=AHV_DIAGNOSTIC_RECOVERY_READBACK;goto restore;
    }
    report.inhibited=1;
    uint32_t cfg=(report.cfg_before&~3u)|1u;
    uint32_t mode=(report.mode_before&~0xf1u)|0xb1u;
    AHV_DIAG_RECOVERY_WRITE(page,0xb4,cfg);
    AHV_DIAG_RECOVERY_WRITE(page,0xb8,mode);
    report.reload_issued=1;
    AHV_DIAG_RECOVERY_WRITE(page,0xb0,0x14afu);
    AHV_DIAG_RECOVERY_BARRIER();
    report.cfg_after=AHV_DIAG_RECOVERY_READ(page,0xb4);
    report.mode_after=AHV_DIAG_RECOVERY_READ(page,0xb8);
    report.published_after=(uint32_t)(uintptr_t)AHV_DIAG_RECOVERY_PET_PAGE();
    report.expired_after=AHV_DIAG_RECOVERY_EXPIRED();
    report.pets_after=AHV_DIAG_RECOVERY_PETS();
    if(report.cfg_after!=cfg || report.mode_after!=mode || report.published_after ||
       report.expired_after!=1 || report.pets_after!=report.pets_before) {
        report.error=AHV_DIAGNOSTIC_RECOVERY_READBACK;goto restore;
    }
    report.armed=1;report.error=0;
restore:
    /* Re-enabling may take an AST. Publication/inhibition/readback are already
     * complete, and no further watchdog writes occur after this point. */
    (void)AHV_DIAG_RECOVERY_IRQ(irq);
done:
    report.complete=1;__atomic_store_n(&state,2,__ATOMIC_RELEASE);
    return report.error;
}
#else
int ahv_diagnostic_recovery_prepare(void)
{return AHV_DIAGNOSTIC_RECOVERY_DISABLED;}
#endif
const AhvDiagnosticRecoveryReport *ahv_diagnostic_recovery_report(void)
{return &report;}
