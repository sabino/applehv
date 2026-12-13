/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_CONTROLLER_H
#define AHV_USB_NATIVE_CONTROLLER_H
#include "transfers.h"

/* Original finite full-speed controller boundary. The parent serializes all
 * calls on the family workloop. Transport operations must not complete a
 * request or call back into this boundary inline. Packet progress is reported
 * separately, after the corresponding real bus operation. No operation grants
 * a clock/PHY/PMIC lease or drives host VBUS. */
typedef struct {
    void *context;
    int (*ready)(void *); /* Verified peripheral routing, forced FS and FIFO lease. */
    int (*cable)(void *);
    int (*speed)(void *); /* -1 before reset, 1 negotiated FS; never advertise HS. */
    int (*connect)(void *,int);
    int (*stage_address)(void *,uint8_t);
    int (*apply_address)(void *,uint8_t);
    int (*enable)(void *,uint8_t,uint8_t,uint16_t,uint8_t,uint16_t);
    int (*disable)(void *,uint8_t);
    int (*stall)(void *,uint8_t,int);
    int (*halted)(void *,uint8_t);
    int (*reset_toggle)(void *,uint8_t);
    int (*flush)(void *,uint8_t);
} AhvUsbTransport;
typedef struct {
    uint8_t direction,type,interval;
    uint16_t max_packet;
} AhvUsbPipePlan;
enum { AHV_USB_FUNCTION_PIPES=5 };
typedef struct {
    AhvUsbTransfers transfers;
    AhvUsbTransport transport;
    uint8_t endpoint_ids[AHV_USB_FUNCTION_PIPES];
    uint8_t planned,descriptors_ready,configuration,connect_requested,connected;
    uint8_t stopped,staged_address;
    int error;
} AhvUsbController;

int ahv_usb_controller_init(AhvUsbController *,const AhvUsbMemory *,const AhvUsbTransport *);
/* Exactly alternate zero of PTP (OUT, IN, interrupt IN), then Mux (OUT, IN).
 * Validation is complete before a single endpoint-ID byte is written. */
int ahv_usb_controller_plan(AhvUsbController *,const AhvUsbPipePlan *,unsigned,
                            uint8_t *,unsigned);
int ahv_usb_controller_descriptors(AhvUsbController *,int valid);
int ahv_usb_controller_connect(AhvUsbController *,int);
int ahv_usb_controller_reconcile(AhvUsbController *);
int ahv_usb_controller_configuration(AhvUsbController *,int valid);
int ahv_usb_controller_activate(AhvUsbController *,uint8_t,uint8_t,uint16_t,uint8_t);
int ahv_usb_controller_deactivate(AhvUsbController *,uint8_t);
int ahv_usb_controller_submit(AhvUsbController *,uint8_t,void *,uint32_t,uint64_t,uint32_t);
int ahv_usb_controller_abort(AhvUsbController *,uint8_t,int);
int ahv_usb_controller_stall(AhvUsbController *,uint8_t,int);
int ahv_usb_controller_halted(AhvUsbController *,uint8_t);
int ahv_usb_controller_toggle(AhvUsbController *,uint8_t);
int ahv_usb_controller_stage_address(AhvUsbController *,uint8_t);
int ahv_usb_controller_apply_address(AhvUsbController *,uint8_t);
/* Guard ingress before the stock family can acknowledge unsupported FS setup.
 * A false result requires a real EP0 STALL by the transport. */
int ahv_usb_controller_setup_allowed(const void *,uint32_t);
int ahv_usb_controller_stop(AhvUsbController *,int);
#endif
