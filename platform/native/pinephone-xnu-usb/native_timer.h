/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_TIMER_H
#define AHV_USB_NATIVE_TIMER_H
#include "native_probe.h"
#define AHV_USB_TIMER_KERNEL_SHA256 \
    "f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9"
typedef struct {
    uint32_t abi_version,bytes,guards_valid,attempts,owned,attached;
    uint32_t owner_retained,loop_retained,armed,stopping,callback_active;
    uint32_t callbacks,polls,late_callbacks,arm_requests,cancel_requests;
    uint32_t interval_samples,below_half_ms,below_one_ms,below_two_ms;
    uint32_t below_five_ms,five_ms_or_more,context_failures,gate_failures;
    uint32_t requested_interval_ms;
    /* Nanosecond observations inside the gated action. Interval buckets above
     * are disjoint. max_callback_ns measures the timed poll/statistics span,
     * excluding context verification, gate entry and subsequent rearming. */
    uint64_t first_callback_ns,last_callback_ns,min_interval_ns,max_interval_ns;
    uint64_t total_interval_ns,max_callback_ns;
    int32_t error,arm_error,cleanup_error,remove_error;
} AhvUsbNativeTimerReport;
/* Explicit trial-only, normal thread with IRQs enabled. Exact immutable input
 * identity plus runtime code/vtable guards are required. The live owner/loop
 * come only from the publication adapter; no caller-supplied synthetic owner.
 * A 1 ms one-shot is a request: measured callback intervals establish cadence.
 * Callback buffers/state and all references remain alive until reboot. */
int ahv_usb_native_timer_start(AhvUsbPrint,const char *build,
                               const char *original_kernel_sha256);
/* Under the same family gate, stops rearming, cancels/disables and attempts
 * removal. BUSY after any owned timer deliberately retains creator, owner
 * and loop references: cancellation/removal do not prove workers drained.
 * Caller must separately stop the real transport; this never frees leases.
 * A never-started empty module is an unconditional no-op cleanup. */
int ahv_usb_native_timer_cleanup(void);
/* Last-operation word snapshot; no MMIO or calls into Apple objects. */
const AhvUsbNativeTimerReport *ahv_usb_native_timer_report(void);
#endif
