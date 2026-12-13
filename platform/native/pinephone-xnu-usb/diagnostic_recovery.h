/* SPDX-License-Identifier: MIT */
#ifndef AHV_DIAGNOSTIC_RECOVERY_H
#define AHV_DIAGNOSTIC_RECOVERY_H
#include <stdint.h>
enum {
    AHV_DIAGNOSTIC_RECOVERY_DISABLED=-1,AHV_DIAGNOSTIC_RECOVERY_BUSY=-2,
    AHV_DIAGNOSTIC_RECOVERY_NOT_READY=-3,AHV_DIAGNOSTIC_RECOVERY_CONFLICT=-4,
    AHV_DIAGNOSTIC_RECOVERY_READBACK=-5,AHV_DIAGNOSTIC_RECOVERY_ALREADY=-6
};
typedef struct {
    uint32_t abi,bytes,attempted,complete,guards_valid,irq_before;
    uint32_t page,published_before,published_after,expired_before,expired_after;
    uint32_t pets_before,pets_after,cfg_before,mode_before,cfg_after,mode_after;
    uint32_t inhibit_issued,inhibited,reload_issued,armed;
    int32_t error;
} AhvDiagnosticRecoveryReport;
/* Explicit diagnostic build only. No map/PMIC/RTC/logging, and no loop/retry.
 * CPU0 and the generated exact-build guards must admit the saved Device page.
 * IRQ pets are permanently inhibited before a single16s watchdog arm. An
 * issued inhibition is never undone, including on readback/error paths. */
int ahv_diagnostic_recovery_prepare(void);
const AhvDiagnosticRecoveryReport *ahv_diagnostic_recovery_report(void);
#endif
