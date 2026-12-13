/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_RECEIVE_CAPTURE_H
#define AHV_USB_NATIVE_RECEIVE_CAPTURE_H
#include "native_log_capture.h"
#define AHV_RECV_CAPTURE_CAPACITY 96u
typedef struct {
    uint32_t sequence,pid,version,thread,fd,requested,flags,nocancel;
    uint64_t begin,end;
    int32_t nread_rc,nread_length,nread,returned,result;
    uint32_t finished;
} AhvReceiveCall;
/* Exact-build kernel sysent data slots only. Both forward their own original
 * three-argument entry, retaining cancellation and return-value semantics.
 * No user buffer is read. Only current lockdownd's proven loopback62078 socket
 * is observed; fileproc refs/observer locks end before the blocking syscall. */
int ahv_receive_wrapper(void *,const uint32_t *,int32_t *);
int ahv_receive_nocancel_wrapper(void *,const uint32_t *,int32_t *);
/* Freeze precedes serialization. A completion arriving after freeze is
 * deliberately omitted, not proof that its syscall remained blocked. */
int ahv_receive_capture_freeze(void);
const AhvReceiveCall *ahv_receive_capture_record(uint32_t);
void ahv_receive_capture_dump(AhvLogPrint);
#endif
