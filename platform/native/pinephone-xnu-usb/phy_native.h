/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_PHY_NATIVE_H
#define AHV_USB_PHY_NATIVE_H
#include "native_probe.h"

/* Root supplies a read-only external VBUS measurement, never a forced ISCR
 * value. Zero means a valid uint8_t boolean was returned; negatives are read
 * failures. Called with IRQs excluded from an admitted normal thread. Preserve
 * the incoming IRQ mask, and do not infer interrupt context from that mask. */
typedef int (*AhvUsbPhyCableRead)(uint8_t *present);
typedef struct {
    uint32_t abi_version,bytes,mapped_pages,initial_valid,latest_valid;
    uint32_t initial[3],latest[3],reads,writes,barriers;
    uint32_t owned,uncertain,active;
    int32_t error,cleanup_error;
} AhvUsbPhyNativeReport;

/* Explicit exclusive peripheral owner only, normal thread and IRQs enabled.
 * Acquire the existing native clock lease first; connect only after PHY
 * acquire/verify succeeds. No controller, PMIC, host power or PHY tuning is
 * programmed here. Two exact 4 KiB Device pages are admitted before PHY MMIO. */
int ahv_usb_phy_native_acquire(AhvUsbMapIO,AhvUsbMapDevice,AhvUsbPhyCableRead);
int ahv_usb_phy_native_verify(void);
/* Read-only physical readiness to disconnect/drain when cable truth is absent
 * or unknown; full verify is still required for connection admission. */
int ahv_usb_phy_native_verify_hardware(void);
/* Caller disconnects/drains first. Keep the native clock lease until this
 * returns zero and owned/uncertain are zero. Failed cleanup retains mappings,
 * cable callback and restoration claims for retry. */
int ahv_usb_phy_native_cleanup(void);
/* No MMIO. Words are first/latest successful reads, not an atomic snapshot.
 * Register ordering is ISCR, route, PMU0 control; mapped_pages bits are PHY/PMU.
 * Device mappings themselves use the existing persistent io_map lifetime. */
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void);
#endif
