/* SPDX-License-Identifier: MIT */
#ifndef AHV_PROCESS_OBSERVER_H
#define AHV_PROCESS_OBSERVER_H
#include <stdint.h>

#define AHV_PROCESS_OBSERVER_ABI 1u
#define AHV_PROCESS_OBSERVER_CAPACITY 64u
#define AHV_OBSERVER_START_BOOT_HOOKS_VERIFIED 1u
#define AHV_PROCESS_QUERY_ABI 1u
#define AHV_PROCESS_QUERY_CAPACITY 64u
enum {
    AHV_QUERY_ACTIVATION=0, AHV_QUERY_KERNEL_CONTEXT=1,
    AHV_QUERY_CURRENT_THREAD=2, AHV_QUERY_USER_STATE=3,
    AHV_QUERY_SYSCALL_CONTEXT=4, AHV_QUERY_FRAME_RANGE=5,
    AHV_QUERY_FRAME0_COPY=6, AHV_QUERY_FRAME_CHAIN=7,
    AHV_QUERY_FRAME1_COPY=8, AHV_QUERY_OTHER_CALLER=9
};
/* Opt-in exact-build query observations. These are copied scalar values,
 * not retained thread/user pointers. caller_pc is the caller return address,
 * not an arbitrary backtrace. tick precedes forwarding; result is its real
 * return value. A failure reason never selects the activation answer. */
typedef struct {
    uint32_t sequence,pid,version,reason;
    uint64_t tick;
    uint32_t pc,lr,cpsr,sp,r7,frame1,sysctlbyname_return,caller_pc,r12;
    int32_t copyin_error,result;
    uint32_t activation_selected;
} AhvProcessObserverQuery;
typedef struct {
    uint32_t abi_version,record_bytes,capacity,count,attempted,overflow;
    uint32_t contention_dropped,max_retained_sequence;
    uint64_t sampled_tick;
} AhvProcessObserverQuerySnapshot;
enum {
    AHV_OBSERVER_EXEC_RETURN=1, AHV_OBSERVER_IMAGE_SUCCESS=2,
    AHV_OBSERVER_HW_MACHINE_RESULT=3, AHV_OBSERVER_EXIT_NORMAL=4,
    AHV_OBSERVER_EXIT_FALLBACK=5
};
/* Published rows are immutable. A copied name is exact lockdownd, never a
 * retained proc/name pointer. Tick is the caller-supplied architectural clock. */
typedef struct {
    uint32_t sequence,kind,pid,version;
    uint64_t tick;
    int32_t result;
    uint32_t raw_status;
    char name[16];
} AhvProcessObserverEvent;
typedef struct {
    uint32_t abi_version,bytes,event_bytes,capacity;
    uint32_t start_flags,count,attempted,overflow,contention_dropped;
    uint32_t exec_instances,scoped_instances,exec_restarts_lower_bound;
    uint32_t coverage_qualified;
    uint32_t max_retained_sequence;
    uint64_t sampled_tick;
} AhvProcessObserverSnapshot;
/* start_flags is supplied by the guarded boot-profile builder. Coverage is
 * qualified only for these installed hooks, not unobserved vfork/reap paths.
 * exec_instances dedups successful exec/image PID+version pairs in retained
 * rows. Scoped-only queries never imply a restart. attempted excludes the
 * separately counted nonblocking contention drops; overflow=count loss.
 * Both accessors leave output untouched on failure. snapshot can return -2
 * if another writer owns publication. No callbacks occur while it owns it. */
int ahv_observer_snapshot(AhvProcessObserverSnapshot *output);
int ahv_observer_copy_event(uint32_t index,AhvProcessObserverEvent *output);
void ahv_observer_dump(void (*log)(const char *,...));
/* dump_until limits copied rows. Its summary is explicitly sampled at dump
 * time; callers must retain snapshot() at SYN for the actual SYN boundary. */
void ahv_observer_dump_until(void (*log)(const char *,...),uint32_t max_events);
/* Query count is a separate immutable-prefix boundary. A dump-time query
 * summary must not be substituted for a caller's earlier SYN snapshot. */
int ahv_observer_query_snapshot(AhvProcessObserverQuerySnapshot *output);
int ahv_observer_copy_query(uint32_t index,AhvProcessObserverQuery *output);
void ahv_observer_dump_queries_until(void (*log)(const char *,...),uint32_t max_queries);
int ahv_observer_exec_wrapper(void *process,void *args,void *retval);
int ahv_observer_image_wrapper(void *image);
int ahv_observer_hw_machine_wrapper(void *oid,void *arg1,int arg2,void *request);
void ahv_observer_exit_prepare_normal(void *process,uint32_t status);
void ahv_observer_exit_prepare_fallback(void *process,uint32_t status);
#endif
