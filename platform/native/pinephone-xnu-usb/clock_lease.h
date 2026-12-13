/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_CLOCK_LEASE_H
#define AHV_USB_CLOCK_LEASE_H
#include <stdint.h>
#include "transfers.h"

/* CCU offsets only. The caller provides Device-mapped access, exclusive OTG/
 * PHY0 ownership, and serialization with other CCU writers. enter/leave must
 * also preserve interrupt state across the bounded shared-register RMWs.
 * This does not map hardware, change CPU clocks, route a PHY or connect USB. */
typedef struct {
    void *context;
    int (*read)(void *,uint16_t offset,uint32_t *);
    int (*write)(void *,uint16_t offset,uint32_t);
    uint32_t (*enter)(void *);
    void (*leave)(void *,uint32_t token);
} AhvUsbClockOps;
typedef struct {
    AhvUsbClockOps ops;
    uint32_t saved[3];
    uint8_t owned,uncertain,active;
    int last_error,cleanup_error;
} AhvUsbClockLease;

/* Start with a zero-filled lease. acquire errors may retain acquired fields;
 * always dispose before reusing it. dispose stops at the first failure and
 * retains that field and its prerequisite clocks for an explicit retry.
 * Only verify()==0 permits access by an independently prepared controller. */
int ahv_usb_clock_acquire(AhvUsbClockLease *,const AhvUsbClockOps *);
int ahv_usb_clock_verify(AhvUsbClockLease *);
int ahv_usb_clock_dispose(AhvUsbClockLease *);
#endif
