/* SPDX-License-Identifier: MIT */
#ifndef AHV_INPUT_TRIAL_ADMISSION_H
#define AHV_INPUT_TRIAL_ADMISSION_H
#include <stdint.h>
#define AHV_INPUT_TRIAL_ORIGINAL_SHA256 \
 "f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9"
enum { AHV_INPUT_TRIAL_ARGUMENT=-1, AHV_INPUT_TRIAL_CONTEXT=-2,
       AHV_INPUT_TRIAL_BUSY=-3, AHV_INPUT_TRIAL_GUARD=-4,
       AHV_INPUT_TRIAL_CLOSED=-5, AHV_INPUT_TRIAL_STATE=-6 };
typedef struct {
    uint32_t abi_version,bytes,guards_valid,closing,active,ready_busy;
    uint32_t retained_service,owned_call,quiescent,cleanup_clean;
    uint32_t admitted,denied,rearms,cancels,last_cancel_membership;
    int32_t admission_error,operation_error,last_poll_result,cleanup_error;
} AhvInputTrialReport;
/* All live entry points are CPU0, IRQ-enabled SVC, outside the interrupt
 * stack. One session only. ready_enter counts initial setup through rearm;
 * the caller MUST leave on every admitted exit. It explicitly retains the
 * exact stock button service once. No release/free/reopen API exists. */
int ahv_input_trial_ready_enter(const char *,const char *,void *service);
int ahv_input_trial_callback_enter(void);
int ahv_input_trial_call_owned(void *call,uintptr_t callback);
int ahv_input_trial_may_rearm(void);
int ahv_input_trial_leave(void);
int ahv_input_trial_ready_leave(void);
void ahv_input_trial_operation_result(int);
/* Sensor-only POLL ABI: -3 is not-ready and -22 is TWI busy. Hard errors
 * remain recorded and close parent admission. */
void ahv_input_trial_poll_result(int);
/* Sticky close, then BUSY while admitted work remains. Final cancel occurs
 * only after zero, catching any previously approved racing rearm. Zero is
 * admitted hardware acknowledgement, never callback join. Dependencies stay
 * resident/retained until whole-reset, including late denied epilogues. */
int ahv_input_trial_close(void);
int ahv_input_trial_cleanup_record(int cleanup_error,int clean_status);
int ahv_input_trial_halt_ready(void);
/* Cached metadata snapshot, CPU0; preserves incoming IRQ mask. */
int ahv_input_trial_report(AhvInputTrialReport *);
#endif
