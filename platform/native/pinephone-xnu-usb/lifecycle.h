/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_LIFECYCLE_H
#define AHV_USB_LIFECYCLE_H
#include <stdint.h>
#include "transfers.h"
/* Unpublished controller construction. A returned error leaves every resource
 * either released or explicitly owned for a retry; this never publishes. */
typedef struct {
    void *context;
    void *(*object)(void *);
    int (*initialize)(void *,void *);
    void *(*loop)(void *);
    int (*install)(void *,void *,void *);
    void *(*gate)(void *,void *);
    int (*add)(void *,void *,void *);
    int (*remove)(void *,void *,void *);
    int (*attach)(void *,void *,void *);
    void (*detach)(void *,void *,void *);
    int (*start)(void *,void *,void *);
    void (*stop)(void *,void *,void *);
    void (*clear)(void *,void *);
    void (*release)(void *,void *);
} AhvUsbLifecycleOps;
typedef struct {
    AhvUsbLifecycleOps ops;
    void *object,*loop,*gate,*parent;
    uint8_t initialized,installed,added,attached,started;
    int cleanup_error;
} AhvUsbLifecycle;
int ahv_usb_lifecycle_prepare(AhvUsbLifecycle *,const AhvUsbLifecycleOps *,void *parent);
int ahv_usb_lifecycle_dispose(AhvUsbLifecycle *);
int ahv_usb_lifecycle_owned(const AhvUsbLifecycle *);
#endif
