/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_PHY_SERIAL_H
#define AHV_USB_PHY_SERIAL_H
#include <stdint.h>
#include "transfers.h"

enum { AHV_USB_PHY_SERIAL_ADDRESS=0x01c19410u };
/* The adapter bounds every access to this one Device-mapped command port.
 * All callbacks execute inside enter/leave. They must not recursively acquire
 * a nonrecursive shared lock. Zero return means success, otherwise failure.
 * exclusive_ready proves a PHY0 lease acquired from an asserted reset, current
 * clocks/reset readiness, disconnected controller and inactive PHY1/EHCI/OHCI,
 * including exclusive ownership of the common calibration and serial port.
 * It is checked immediately before EVERY write, including each rising pulse.
 * These are original numeric operations, not a copied upstream implementation.
 */
typedef struct {
    void *context;
    int (*read32)(void *,uint32_t *);
    int (*write32)(void *,uint32_t);
    int (*read8)(void *,uint8_t *);
    int (*write8)(void *,uint8_t);
    int (*barrier)(void *);
    uint32_t (*enter)(void *);
    void (*leave)(void *,uint32_t);
    int (*exclusive_ready)(void *);
} AhvUsbPhySerialOps;

typedef struct {
    AhvUsbPhySerialOps ops;
    uint32_t initial,latest,expected,pending;
    uint32_t reads32,reads8,writes32,writes8,barriers,exclusive_checks;
    uint32_t pulses_attempted,pulses_completed,transactions_completed;
    uint8_t initial_valid,latest_valid,started,active,issued;
    uint8_t transport_owned,uncertain,reset_required;
    int error,cleanup_error;
} AhvUsbPhySerial;

/* Zero-initialize once. Exactly three fixed A64 transactions are admitted:
 * hidden0x0c=1/1bit (common), hidden0x20=0x14/5bits, hidden0x2a=3/2bits.
 * No controller connect, PMIC, ANX, PHY1 strobe, HCI passby or delay/tuning loop.
 * Success records command completion, NOT hidden readback/electrical acceptance.
 * A state is not reusable, even after transport-only restoration.
 */
int ahv_usb_phy_serial_apply(AhvUsbPhySerial *,const AhvUsbPhySerialOps *);
int ahv_usb_phy_serial_verify_command(AhvUsbPhySerial *);
/* Disconnect first. Restore only saved address/data transport bits, with both
 * PHY strobes idle and verified ownership; never restore any hidden analog bit.
 * A high-pulse attempt sets reset_required BEFORE the write, permanently for
 * this state, including ambiguous failures. Command restoration never clears
 * that lifetime claim. Whole-system reset/recovery is the trial exit; the
 * parent must not release PHY ownership while reset_required is set.
 */
int ahv_usb_phy_serial_restore_command(AhvUsbPhySerial *);
#endif
