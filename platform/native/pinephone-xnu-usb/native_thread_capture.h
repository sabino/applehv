/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_THREAD_CAPTURE_H
#define AHV_USB_NATIVE_THREAD_CAPTURE_H
#include "process_observer.h"
#include "snapshot_periodic.h"
enum {
    AHV_THREAD_MAIN_GUARD=1u, AHV_THREAD_SUSPENDED=2u,
    AHV_THREAD_USER_STATE=4u, AHV_THREAD_RESUMED=8u,
    AHV_THREAD_R7_FRAME_CANDIDATES=16u, AHV_THREAD_FRAME_PARTIAL=32u,
    AHV_THREAD_FRAME_CAP=64u, AHV_THREAD_RESUME_FAILED=128u
};
/* Only the exact startup query, current-owned context and original build
 * adapter can acquire these references. No task queue order is used. */
void ahv_thread_capture_main(const AhvProcessObserverQuery *,void *current_thread);
/* Exact-build caller must prove CommCenter's unique main bootstrap check-in
 * before invoking, outside IPC/publication locks. Current proc/thread and
 * PID/generation/name are rechecked here; no generic check-in identifies main. */
void ahv_thread_capture_commcenter(void *borrowed_process,void *current_thread,
                                 uint32_t pid,uint32_t version);
/* Parent provides a sleepable worker, independent finite trial recovery,
 * enabled IRQs and no controller/storage/publication lock. The process is
 * referenced by the parent through this call. Row PID/version must match.
 * Saved user state is not an instantaneous kernel execution PC or a full
 * thread census. Raw r7 frame candidates are a bounded heuristic, not DWARF.
 * Every successful suspend is paired with resume, including all read errors. */
void ahv_thread_sample(void *referenced_process,AhvPeriodicThread *row);
void ahv_commcenter_thread_sample(void *referenced_process,AhvPeriodicThread *row);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
/* Only the scoped receive observer's actual loopback62078 socket proof may
 * identify this current worker. This does not label it the process main. */
void ahv_thread_capture_usb(void *,void *,uint32_t,uint32_t);
void ahv_usb_thread_sample(void *,AhvPeriodicThread *);
#endif
/* Call after parent periodic freeze and before log collection/serialization.
 * A BUSY(-2) release has freed nothing and must never be reported as success. */
int ahv_thread_capture_release(void);
#endif
