/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_CLOCK_NATIVE_H
#define AHV_USB_CLOCK_NATIVE_H
#include "native_probe.h"
/* Explicit unpublished diagnostic only. No PHY programming or soft-connect.
 * Call from thread context with interrupts enabled and no other OTG owner. */
int ahv_usb_clock_native_probe(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice,unsigned);
/* Exclusive peripheral owner keeps this lease until its disconnect/drain.
 * Partial failures must be cleaned up explicitly before another owner starts. */
int ahv_usb_clock_native_acquire(AhvUsbMapIO,AhvUsbMapDevice);
int ahv_usb_clock_native_verify(void);
/* Read-only admission for PHY0's common analog serial calibration. Requires
 * this lease to have acquired PHY0 from reset and both host controllers,
 * PHY1/HSIC and OHCI clocks to be inactive initially and now. It neither
 * proves serial-port ownership nor changes another consumer's clock/reset. */
int ahv_usb_clock_native_phy0_exclusive(void);
int ahv_usb_clock_native_cleanup(void);
#endif
