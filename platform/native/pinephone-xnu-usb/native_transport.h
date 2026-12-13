/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_TRANSPORT_H
#define AHV_USB_NATIVE_TRANSPORT_H
#include "native_probe.h"
#include "phy_native.h"
typedef struct {
    uint32_t abi_version,bytes,attempts,polls,mapped,clock_claim,phy_claim;
    uint32_t started,stopping,publication_owned,descriptors_ready,pending_functions;
    uint32_t cable_valid,cable_present,cable_notified,connected,connection_uncertain;
    uint32_t mmio_reads,mmio_writes,fifo_reads,fifo_writes,barriers;
    uint32_t resets,setups,in_acks,out_packets;
    uint32_t serial_initial,serial_latest,serial_issued,serial_reset_required;
    uint32_t serial_pulses_attempted,serial_pulses_completed,serial_transactions;
    uint32_t controller_power,controller_devctl;
    int32_t error,cleanup_error,clock_error,phy_error,cable_error;
    int32_t serial_error,serial_cleanup_error;
} AhvUsbNativeTransportReport;
/* Explicit trial-only exclusive owner, on a normal thread with IRQs enabled.
 * serial is an explicitly synthetic 40-hex identity supplied by the parent.
 * No production initializer starts this module. Device mappings persist under
 * io_map; only admitted capabilities and restoration claims are managed here. */
int ahv_usb_native_transport_start(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice,
                                   AhvUsbPhyCableRead,const char *serial);
/* The entire PIO poll is under the existing family's recursive command gate.
 * Parent input cadence is only initial enumeration, not pairing throughput. */
int ahv_usb_native_transport_poll(void);
/* Stops real admission/pullup/progress. Stock publication remains retained:
 * BUSY means do not release PHY/clock ownership or reachable callback state.
 * Any attempted analog calibration pulse retains PHY/clock lifetime claims
 * until whole-system reset, even if publication never took ownership. */
int ahv_usb_native_transport_cleanup(void);
/* No MMIO or calls into the family; last-operation word snapshot, not atomic. */
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void);
#endif
