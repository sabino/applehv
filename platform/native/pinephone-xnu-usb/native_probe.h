/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_PROBE_H
#define AHV_USB_NATIVE_PROBE_H
#include <stdint.h>
typedef void (*AhvUsbPrint)(const char *,...);
typedef uintptr_t (*AhvUsbMapIO)(uintptr_t,uint32_t);
typedef uintptr_t (*AhvUsbMapDevice)(uintptr_t,uintptr_t,uintptr_t,uint32_t);
typedef struct {
    uint32_t abi_version,bytes,cycles,constructed,deleted;
    uint32_t meta_before,meta_after;
    int32_t error,cleanup_error;
    uint32_t owned,published,hardware_accessed;
} AhvUsbProbeReport;
int ahv_usb_lifecycle_probe(AhvUsbPrint,unsigned cycles);
int ahv_usb_probe_cleanup(void);
const AhvUsbProbeReport *ahv_usb_probe_report(void);
/* Read only known registers. A gated/reset controller is not accessed.
 * This does not enable clocks, route the PHY, connect, or consume a FIFO. */
int ahv_usb_musb_observe(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice);
#endif
