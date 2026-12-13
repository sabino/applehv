/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_SNAPSHOT_PERIODIC_H
#define AHV_USB_SNAPSHOT_PERIODIC_H
#include <stdint.h>
#include "native_log_capture.h"
#include "native_bootstrap_observer.h"
#ifndef AHV_PERIODIC_CAPACITY
#define AHV_PERIODIC_CAPACITY 25u
#endif
#define AHV_PERIODIC_PROCESS_CAPACITY 2u
#define AHV_PERIODIC_SOCKET_CAPACITY 8u
#define AHV_PERIODIC_INTERVAL_TICKS 120000000ull
typedef struct {
    uint32_t pid,version,exiting,fd_attempts,sockets,errors,drop_errors,kind;
} AhvPeriodicProcess;
typedef struct {
    uint32_t pid,version,fd;
    int32_t type_rc,name_rc,listen_rc,drop_rc;
    int32_t domain,type,protocol,accepting,option_bytes;
    uint8_t address[16];
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    int32_t nread_rc,nread_length,nread,nwrite_rc,nwrite_length,nwrite,rcvbuf_rc,rcvbuf_length,rcvbuf;
#endif
} AhvPeriodicSocket;
/* Optional exact-build adapter fills copied scalars only. An unavailable
 * sample never substitutes a last-seen trap PC for instantaneous thread state. */
typedef struct {
    uint32_t pid,version,available,thread_id;
    int32_t result,read_result;
    uint32_t flags,word_count,regs[17],frame_count,frames[8];
} AhvPeriodicThread;
typedef struct {
    uint32_t sequence,missed_intervals,missed_clipped;
    uint64_t begin_tick,end_tick;
    AhvLogCalendar calendar;
    int32_t history_rc;
    uint32_t events,overflow,contention,exec_instances,restarts,qualified;
    uint32_t process_count,process_overflow,socket_count,socket_overflow;
    int32_t interface_find_rc,interface_list_rc,interface_release_rc;
    uint32_t interface_flags,loopback_address_count,loopback_127001;
    AhvPeriodicProcess processes[AHV_PERIODIC_PROCESS_CAPACITY];
    AhvPeriodicSocket sockets[AHV_PERIODIC_SOCKET_CAPACITY];
    AhvPeriodicThread main_thread;
    AhvPeriodicThread commcenter_thread;
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    AhvPeriodicThread usb_thread;
#endif
    int32_t commcenter_checkin_rc;
    AhvBootstrapStatus commcenter_checkin;
} AhvPeriodicSample;
/* One sleepable worker owns polling. No UART, writes, stop/retry loop or
 * allocations here. Every proc/file/interface/list reference is balanced. */
void ahv_periodic_poll(void);
void ahv_periodic_freeze(void);
uint32_t ahv_periodic_count(void);
const AhvPeriodicSample *ahv_periodic_sample(uint32_t);
void ahv_periodic_dump(AhvLogPrint);
/* USB admission consumes only the last completed, copied census. This is
 * not an instantaneous socket lookup; zero includes unknown/failed samples. */
int ahv_periodic_sample_has_lockdown_listener(const AhvPeriodicSample *);
uint32_t ahv_periodic_lockdown_listener_ready(void);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
/* Diagnostic timing experiment. First completed positive census is stamped
 * once by the single poll owner, release-published and never overwritten.
 * This getter does no socket lookup or wait under the controller gate. */
uint32_t ahv_periodic_lockdown_delayed_ready(void);
#endif
#endif
