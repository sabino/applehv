/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_PHY_LEASE_H
#define AHV_USB_PHY_LEASE_H
#include <stdint.h>
#include "transfers.h"

/* Logical registers, deliberately separate from the PHY serial control port.
 * The adapter maps Device memory and bounds every access to these addresses. */
enum { AHV_USB_PHY_ISCR=0, AHV_USB_PHY_ROUTE=1, AHV_USB_PHY_PMU0=2,
       AHV_USB_PHY_REGISTERS=3 };
enum { AHV_USB_PHY_ISCR_ADDRESS=0x01c19400u,
       AHV_USB_PHY_ROUTE_ADDRESS=0x01c19420u,
       AHV_USB_PHY_PMU0_ADDRESS=0x01c1a810u };

typedef struct {
    void *context;
    int (*read)(void *,uint8_t reg,uint32_t *);
    int (*write)(void *,uint8_t reg,uint32_t);
    int (*barrier)(void *);
    uint32_t (*enter)(void *);
    void (*leave)(void *,uint32_t token);
    /* Zero means a verified exclusive OTG/PHY0 clock/reset lease is ready.
     * external_cable returns an independently measured boolean, never a value
     * inferred from the ISCR force fields or a no-sensor fallback. */
    int (*clock_ready)(void *);
    int (*external_cable)(void *,uint8_t *present);
} AhvUsbPhyOps;
typedef struct {
    AhvUsbPhyOps ops;
    uint32_t saved[AHV_USB_PHY_REGISTERS];
    uint8_t owned,uncertain,active;
    int last_error,cleanup_error;
} AhvUsbPhyLease;

/* Caller excludes every other PHY0 owner. The controller remains disconnected
 * until acquire and verify succeed. Ready inherited fields are adopted without
 * writes; only changed fields gain restoration ownership. No PHY tuning, host
 * power, PHY1, EHCI/OHCI or PMIC access is performed. All callbacks run inside
 * enter/leave and must not recursively take a nonrecursive shared lock. */
int ahv_usb_phy_acquire(AhvUsbPhyLease *,const AhvUsbPhyOps *);
int ahv_usb_phy_verify(AhvUsbPhyLease *);
/* Read-only readiness for safe disconnect/drain after cable loss/error. The
 * same active lease, clocks and exact field ownership are required, but no
 * cable predicate is consumed. This is not admission to connect a device. */
int ahv_usb_phy_verify_hardware(AhvUsbPhyLease *);
/* Disconnect and drain the controller first, keep clocks ready throughout,
 * then dispose the PHY before releasing clocks. Failure retains claims and
 * forbids a fresh acquire; retry disposal instead of pretending cleanup passed.
 * Loss of cable does not prevent restoring an unforced baseline. */
int ahv_usb_phy_dispose(AhvUsbPhyLease *);
#endif
