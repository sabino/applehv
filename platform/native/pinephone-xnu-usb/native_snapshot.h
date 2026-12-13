/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_SNAPSHOT_H
#define AHV_USB_NATIVE_SNAPSHOT_H
#include <stdint.h>
#include "process_observer.h"
#define AHV_SNAPSHOT_PID_LIMIT 256u
#define AHV_SNAPSHOT_FD_LIMIT 256u
#define AHV_SNAPSHOT_PROCESS_CAPACITY 8u
#define AHV_SNAPSHOT_SOCKET_CAPACITY 64u
#define AHV_SNAPSHOT_ADDRESS_CAPACITY 16u
typedef void (*AhvSnapshotPrint)(const char *,...);
typedef struct {
    uint32_t pid,version,exiting,fd_attempts,sockets,socket_errors,drop_errors;
    char name[16];
} AhvSnapshotProcess;
typedef struct {
    uint32_t pid,version,fd;
    int32_t type_rc,name_rc,listen_rc,drop_rc;
    int32_t domain,type,protocol,accepting,option_bytes;
    uint8_t address[128];
} AhvSnapshotSocket;
typedef struct {
    int32_t rc;
    uint8_t address[128];
} AhvSnapshotAddress;
typedef struct {
    uint32_t abi,claimed,published,ignored_connects;
    uint64_t begin_tick,end_tick;
    uint32_t requested_socket,requested_flags;
    uint8_t requested_address[16];
    int32_t connect_result;
    int32_t history_begin_rc,history_end_rc;
    AhvProcessObserverSnapshot history_begin,history_end;
    uint32_t pid18_found,pid18_version,pid18_exiting;
    char pid18_name[16];
    uint32_t process_count,process_overflow,socket_count,socket_overflow;
    int32_t interface_find_rc,interface_list_rc,interface_release_rc;
    uint32_t interface_flags,address_count,address_overflow;
    AhvSnapshotProcess processes[AHV_SNAPSHOT_PROCESS_CAPACITY];
    AhvSnapshotSocket sockets[AHV_SNAPSHOT_SOCKET_CAPACITY];
    AhvSnapshotAddress addresses[AHV_SNAPSHOT_ADDRESS_CAPACITY];
} AhvSnapshotReport;
/* Exact-build callsite adapter. Arguments/result pass to the original KPI. */
int ahv_snapshot_mux_connect(void *,const uint8_t *,int);
void ahv_snapshot_dump(AhvSnapshotPrint);
const AhvSnapshotReport *ahv_snapshot_report(void);
#endif
