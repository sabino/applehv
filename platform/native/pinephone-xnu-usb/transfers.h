/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_TRANSFERS_H
#define AHV_USB_TRANSFERS_H
#include <stddef.h>
#include <stdint.h>

enum { AHV_USB_OK=0, AHV_USB_ARGUMENT=-1, AHV_USB_BUSY=-2,
       AHV_USB_UNSUPPORTED=-3, AHV_USB_NOT_READY=-4, AHV_USB_IO=-5,
       AHV_USB_TIMEOUT=-6, AHV_USB_CANCELLED=-7, AHV_USB_OVERFLOW=-8 };
enum { AHV_USB_ENDPOINTS=6, AHV_USB_QUEUES=12, AHV_USB_REQUESTS=32,
       AHV_USB_MAX_PACKET=512, AHV_USB_FIFO_BYTES=8192 };

/* The family owns the opaque request. complete() is its sole finalizer;
 * an accepted request always gets exactly one call, after it is unlinked.
 * Descriptor preparation and completion belong in this adapter boundary. */
typedef struct {
    void *context;
    uint32_t (*length)(void *, void *);
    int (*prepare)(void *, void *);
    uint32_t (*read)(void *,void *,uint32_t,void *,uint32_t);
    uint32_t (*write)(void *,void *,uint32_t,const void *,uint32_t);
    void (*complete)(void *,void *,int,uint32_t);
} AhvUsbMemory;
typedef struct {
    void *request;
    uint32_t requested,actual,packet;
    uint64_t deadline;
    int16_t next;
    uint8_t used,in_flight,zero_sent;
} AhvUsbRequest;
typedef struct {
    int16_t first,last;
    uint16_t max_packet,fifo_offset;
    uint8_t active,type,stalled,aborting;
} AhvUsbEndpoint;
typedef struct {
    AhvUsbMemory memory;
    AhvUsbEndpoint endpoints[AHV_USB_QUEUES];
    AhvUsbRequest requests[AHV_USB_REQUESTS];
    uint8_t stopping;
} AhvUsbTransfers;

int ahv_usb_transfers_init(AhvUsbTransfers *,const AhvUsbMemory *);
int ahv_usb_endpoint_enable(AhvUsbTransfers *,uint8_t address,uint8_t type,
                            uint16_t max_packet);
int ahv_usb_endpoint_disable(AhvUsbTransfers *,uint8_t address);
int ahv_usb_endpoint_stall(AhvUsbTransfers *,uint8_t address,int stalled);
int ahv_usb_submit(AhvUsbTransfers *,uint8_t address,void *request,
                    uint32_t requested,uint64_t now_ms,uint32_t timeout_ms);
/* next_in copies one packet, but actual remains unchanged until in_acked.
 * No implicit terminator is added for an exact multiple of max_packet. */
int ahv_usb_next_in(AhvUsbTransfers *,uint8_t address,void *,uint32_t capacity,
                    uint32_t *packet_bytes);
int ahv_usb_in_acked(AhvUsbTransfers *,uint8_t address);
int ahv_usb_receive_out(AhvUsbTransfers *,uint8_t address,const void *,uint32_t);
int ahv_usb_abort(AhvUsbTransfers *,uint8_t address,int reason);
void ahv_usb_expire(AhvUsbTransfers *,uint64_t now_ms);
void ahv_usb_transfers_stop(AhvUsbTransfers *,int reason);
unsigned ahv_usb_pending(const AhvUsbTransfers *);
#endif
