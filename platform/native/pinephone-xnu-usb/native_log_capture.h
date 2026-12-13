/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_LOG_CAPTURE_H
#define AHV_USB_NATIVE_LOG_CAPTURE_H
#include <stdint.h>
#define AHV_LOG_WINDOW_BYTES 4096u
#define AHV_LOG_BYTE_CAPACITY (2u*AHV_LOG_WINDOW_BYTES)
/* Stock logger rotates above 65535 bytes. Larger/unusual targets are refused. */
#define AHV_LOG_FILE_SIZE_LIMIT 65536u
#define AHV_LOG_CALLER_SLEEPABLE 1u
#define AHV_LOG_RECOVERY_PREPARED 2u
typedef void (*AhvLogPrint)(const char *,...);
typedef struct { int32_t seconds,microseconds; } AhvLogTimeval;
typedef struct {
    uint64_t before_tick,after_tick;
    AhvLogTimeval calendar;
    uint32_t valid;
} AhvLogCalendar;
typedef struct {
    uint64_t offset;
    int32_t read_rc,residual;
    uint32_t requested,bytes,residual_valid,checksum;
    uint8_t data[AHV_LOG_WINDOW_BYTES];
} AhvLogWindow;
typedef struct {
    uint32_t abi,published,caller_flags,context_valid;
    int32_t result,lookup_rc,put_rc;
    uint32_t vnode_type,reference_acquired,reference_released;
    int64_t size_before,size_after;
    uint32_t size_valid,size_changed,ubc_zero_ambiguous,empty_read_confirmed;
    uint32_t middle_omitted,sized_bytes_covered;
    AhvLogCalendar begin,end;
    AhvLogWindow windows[2];
} AhvLogReport;
/* Same callback/thread only. No sleepable caller is inferred from CPSR alone.
 * Root must prearm independent finite recovery and stop IRQ pets before this
 * call, outside USB/storage locks and before unmount. The flags attest that
 * contract; the exact adapter also rejects masked IRQs or a non-SVC context.
 * One capture per boot, no alloc/CREATE/WRITE/fsync, no UART until refs released.
 * VFS may sleep: byte limits do not bound duration. Normal MAC checks remain. */
int ahv_log_capture(uint32_t caller_flags);
const AhvLogReport *ahv_log_report(void);
void ahv_log_dump(AhvLogPrint);
/* Read-only guest calendar, bracketed by the native 24MHz counter. No host
 * clock-domain equivalence or sub-second accuracy for log ctime is implied. */
void ahv_log_calendar(AhvLogCalendar *);
#endif
