/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_STOCK_STATUS_H
#define AHV_USB_STOCK_STATUS_H
#include "transfers.h"
/* Local negative errno-style results are not Mach/IOKit encoded errors.
 * Preserve actual stock IOReturns in their e0 system domain only. In
 * particular -7 must become the abort value stock control completion ignores. */
static inline uint32_t ahv_usb_stock_status(int rc)
{
    switch(rc) {
        case AHV_USB_OK:return 0;
        case AHV_USB_ARGUMENT:return 0xe00002c2u;
        case AHV_USB_UNSUPPORTED:return 0xe00002c7u;
        case AHV_USB_NOT_READY:return 0xe00002d8u;
        case AHV_USB_CANCELLED:return 0xe0004050u;
        default:return ((uint32_t)rc&0xff000000u)==0xe0000000u?
            (uint32_t)rc:0xe00002bcu;
    }
}
#endif
