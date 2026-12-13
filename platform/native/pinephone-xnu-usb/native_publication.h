/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_NATIVE_PUBLICATION_H
#define AHV_USB_NATIVE_PUBLICATION_H
#include "native_controller.h"
#include "native_probe.h"
typedef struct {
    uint32_t abi_version,bytes,owned,started,published,pending_functions;
    uint32_t planned,descriptors_ready,connected,configured;
    uint32_t submissions,completions,callback_active,actual_bytes;
    uint32_t descriptor_bytes,power_code,power_current;
    int32_t error,transport_error;
} AhvUsbPublicationReport;
enum { AHV_USB_EVENT_RESET=0, AHV_USB_EVENT_SUSPEND=1, AHV_USB_EVENT_RESUME=2 };
/* One exact-build controller at a time. serial is an explicitly synthetic
 * research identity (exactly 40 hexadecimal characters); align it with the
 * guest's synthetic identity before pairing. max_power is in 2 mA units
 * and cannot exceed the stock 500 mA advertisement. This does not alter PMIC.
 * Called on a normal thread with interrupts enabled, not from hard IRQ. */
int ahv_usb_native_controller_start(AhvUsbPrint,const AhvUsbTransport *,const char *serial,
                                    uint8_t attributes,uint8_t max_power);
/* Polling, packet and bus methods serialize through the real family gate.
 * Root owns hardware IRQ/timer cancellation and marshals calls onto a thread.
 * next_in does not imply ACK; ack_in is only for measured bus ACK progress. */
int ahv_usb_native_controller_poll(void);
/* Execute a finite original transport action under the same live family gate.
 * Its sink APIs may reenter this recursive gate on the same normal thread. */
int ahv_usb_native_controller_serialized(int (*callback)(void *),void *context);
/* Borrowed real stock owner/loop, returned only inside the family's gate.
 * A timer adapter must retain them before scheduling reachable callbacks. */
int ahv_usb_native_controller_timer_context(void **owner,void **workloop);
int ahv_usb_native_controller_next_in(uint8_t,void *,uint32_t,uint32_t *);
int ahv_usb_native_controller_ack_in(uint8_t);
int ahv_usb_native_controller_out(uint8_t,const void *,uint32_t);
int ahv_usb_native_controller_control(const void *,int setup,uint32_t);
/* A transport has captured the new SETUP before calling these. Cancellation
 * must drain old hardware state; clear EP0 software halts before fresh setup. */
int ahv_usb_native_controller_cancel(uint8_t);
int ahv_usb_native_controller_clear_control_halt(void);
int ahv_usb_native_controller_event(unsigned);
int ahv_usb_native_controller_cable(int present);
/* Disconnect/abort only: published stock child timer/gate teardown is not
 * proven. Controller, loop and clients remain owned for normal callbacks and
 * reboot recovery. This never calls unsafe inherited base stop or force free. */
int ahv_usb_native_controller_stop(void);
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void);
#if defined(AHV_USB_RECEIVE_EVIDENCE) && AHV_USB_RECEIVE_EVIDENCE == 1
#include "receive_evidence.h"
/* Call under the existing controller gate; returns frozen copied metadata. */
const AhvUsbReceiveEvidence *ahv_usb_native_receive_evidence_freeze(void);
#endif
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
/* Actual family disconnect/connect, without permanent stop or fabricated
 * physical cable state. OFF disables/aborts real queues and checks their drain.
 * The native policy owner prevents recursive ticket issuance during callbacks. */
int ahv_usb_native_controller_lockdown_recycle(int on);
int ahv_usb_native_lockdown_connect_reconcile(AhvUsbController *,int admission_on);
void ahv_usb_native_lockdown_connect_dump(AhvUsbPrint);
#endif
#endif
