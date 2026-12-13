/* SPDX-License-Identifier: MIT */
#ifndef AHV_NATIVE_BOOTSTRAP_OBSERVER_H
#define AHV_NATIVE_BOOTSTRAP_OBSERVER_H
#include <stdint.h>
#define AHV_BOOTSTRAP_CAPACITY 8u
enum {
 AHV_BOOTSTRAP_PENDING=0,AHV_BOOTSTRAP_SUCCESS=1,AHV_BOOTSTRAP_REMOTE_ERROR=2,
 AHV_BOOTSTRAP_COPY_ERROR=3,AHV_BOOTSTRAP_MALFORMED_REPLY=4,
 AHV_BOOTSTRAP_TRAP_ERROR=5,AHV_BOOTSTRAP_PUT_ERROR=6,
 AHV_BOOTSTRAP_SUPERSEDED=7,AHV_BOOTSTRAP_FROZEN_UNKNOWN=8
};
typedef struct {
 uint32_t sequence,pid,version,thread,user_buffer,reply_port;
 uint64_t request_tick,reply_tick;
 uint32_t request_bits,request_header_size,request_id,send_size,receive_size;
 uint32_t flags_low,flags_high,status;
 int32_t request_copy_error,reply_copy_error,trap_result,put_result,retcode;
 uint32_t trap_return_valid,put_return_valid,reply_id,reply_bits,reply_size;
 uint32_t descriptor_count,service_port,descriptor_disposition,descriptor_type,retcode_valid;
} AhvBootstrapEvent;
typedef struct {
 uint32_t abi,bytes,enabled,frozen,candidate_traps,matching_requests;
 uint32_t count,overflow,copy_errors,rejected_requests,busy_publications;
 AhvBootstrapEvent events[AHV_BOOTSTRAP_CAPACITY];
} AhvBootstrapReport;
/* args is the stock kernel argument vector, not an unchecked user pointer.
 * Both adapters forward the original call exactly once and preserve its result.
 * No request, user write, service state change, logger or physical IRQ occurs. */
int ahv_bootstrap_mach_msg(void *args);
int ahv_bootstrap_ipc_put(uint32_t user_buffer,void *kmsg,uint32_t bytes);
/* Retire pending owned thread refs outside publication lock before serialization.
 * Missing/continued/invalid replies remain explicitly unknown, never success. */
typedef struct {
 uint32_t observed_requests,successes,errors,pending,unknown,last_status,last_sequence,last_rc_valid,global_overflow;
 int32_t last_rc;
} AhvBootstrapStatus;
typedef void (*AhvBootstrapLogPrint)(const char *,...);
int ahv_bootstrap_release(void);
void ahv_bootstrap_freeze(void);
int ahv_bootstrap_status(uint32_t pid,uint32_t version,AhvBootstrapStatus *out);
void ahv_bootstrap_dump(AhvBootstrapLogPrint);
const AhvBootstrapReport *ahv_bootstrap_report(void);
#endif
