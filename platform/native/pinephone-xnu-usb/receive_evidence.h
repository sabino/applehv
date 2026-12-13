/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_RECEIVE_EVIDENCE_H
#define AHV_USB_RECEIVE_EVIDENCE_H
#include <stdint.h>
#include <stddef.h>
#define AHV_USB_RECEIVE_EVIDENCE_ACTIVE 32u
#define AHV_USB_RECEIVE_EVIDENCE_RECORDS 64u
/* Diagnostic only. The real controller gate owns all calls, including freeze.
 * Hash only the existing PIO source bytes after writeBytes returns. This is
 * neither a descriptor readback nor proof that stock BSD consumed the bytes.
 * No extra descriptor operation, hardware read, payload retention or callback.
 * FNV32 is a fault-localization checksum, not cryptographic byte identity. */
typedef struct {
    uintptr_t key;
    uint32_t ordinal,endpoint,requested,source_bytes,fnv1a,write_calls,flags,readback_bytes;
} AhvUsbReceiveActive;
typedef struct {
    uint32_t ordinal,endpoint,requested,actual,source_bytes,fnv1a,write_calls,flags,readback_bytes;
    int32_t status,synchronize_rc,complete_rc;
} AhvUsbReceiveRecord;
typedef struct {
    uint32_t abi_version,bytes,prepared,completed,count,overflow,active_overflow;
    uint32_t unmatched_writes,unmatched_completions,frozen;
    AhvUsbReceiveActive active[AHV_USB_RECEIVE_EVIDENCE_ACTIVE];
    AhvUsbReceiveRecord records[AHV_USB_RECEIVE_EVIDENCE_RECORDS];
} AhvUsbReceiveEvidence;
void ahv_usb_receive_prepare(AhvUsbReceiveEvidence *,uintptr_t,uint32_t,uint32_t);
void ahv_usb_receive_write(AhvUsbReceiveEvidence *,uintptr_t,uint32_t,const void *,uint32_t,uint32_t);
/* An opt-in native caller may read back at most its existing 64-byte chunk.
 * Query first: frozen/untracked requests must perform no extra operation. */
int ahv_usb_receive_readback_wanted(AhvUsbReceiveEvidence *,uintptr_t);
void ahv_usb_receive_readback(AhvUsbReceiveEvidence *,uintptr_t,const void *,const void *,uint32_t,uint32_t);
void ahv_usb_receive_complete(AhvUsbReceiveEvidence *,uintptr_t,uint32_t,int,int,int);
void ahv_usb_receive_freeze(AhvUsbReceiveEvidence *);
#endif
