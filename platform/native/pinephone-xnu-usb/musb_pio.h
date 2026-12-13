/* SPDX-License-Identifier: MIT */
#ifndef AHV_MUSB_PIO_H
#define AHV_MUSB_PIO_H
#include "native_controller.h"
/* Parent owns device mapping, clock/PHY lease, cable truth and serialization.
 * Every operation returns 0 on actual success; FIFO operations return the
 * measured copied count. No transport method invokes a stock sink callback.
 * poll() runs on the same normal thread as the family gate, never hard IRQ. */
typedef struct {
    void *context;
    int (*ready)(void *);
    int (*cable)(void *);
    int (*read8)(void *,uint16_t,uint8_t *);
    int (*read16)(void *,uint16_t,uint16_t *);
    int (*write8)(void *,uint16_t,uint8_t);
    int (*write16)(void *,uint16_t,uint16_t);
    uint32_t (*read_fifo)(void *,uint16_t,void *,uint32_t);
    uint32_t (*write_fifo)(void *,uint16_t,const void *,uint32_t);
} AhvMusbPioOps;
typedef struct {
    void *context;
    int (*next_in)(void *,uint8_t,void *,uint32_t,uint32_t *);
    int (*ack_in)(void *,uint8_t);
    int (*out)(void *,uint8_t,const void *,uint32_t);
    int (*control)(void *,const void *,int,uint32_t);
    int (*event)(void *,unsigned); /* 0 real reset, 1 suspend, 2 resume. */
    int (*cable)(void *,int);
    int (*cancel)(void *,uint8_t); /* Genuine queue cancellation, not reset. */
    int (*clear_control_halt)(void *); /* Both real controller/queue EP0 directions. */
} AhvMusbPioSink;
enum { AHV_MUSB_EP0_IDLE=0, AHV_MUSB_EP0_IN=1, AHV_MUSB_EP0_OUT=2,
       AHV_MUSB_EP0_WAIT_STATUS_IN=3, AHV_MUSB_EP0_STATUS_IN=4,
       AHV_MUSB_EP0_STATUS_OUT=5 };
typedef struct {
    uint32_t generation;
    uint16_t packet_bytes,fifo;
    uint8_t enabled,type,interval,halted,pending,retry,rx_held;
    uint8_t packet[64];
} AhvMusbPioEndpoint;
typedef struct {
    uint32_t abi_version,bytes,polls,resets,setups,in_acks,out_packets;
    uint32_t in_bytes,out_bytes,usb_latch,tx_latch,rx_latch;
    uint32_t initialized,connected,connection_uncertain,ep0_stage,address;
    int32_t speed,error;
} AhvMusbPioReport;
typedef struct {
    AhvMusbPioOps ops;
    AhvMusbPioSink sink;
    AhvMusbPioEndpoint endpoints[AHV_USB_QUEUES];
    AhvMusbPioReport report;
    uint32_t control_generation;
    uint16_t control_length,control_in,control_out;
    uint8_t setup[8],ep0_stage,ep0_hold_rx,ep0_final,status_ack;
    uint8_t initialized,connected,connection_uncertain,power,address,pending_address,resetting,polling,preserve_setup;
    uint8_t dispatching_setup;
    int8_t speed;
    int error;
} AhvMusbPio;
int ahv_musb_pio_init(AhvMusbPio *,const AhvMusbPioOps *,const AhvMusbPioSink *);
/* Explicit disconnected normalization: force FS, PIO, EP0/address zero,
 * interrupt masks and finite single-buffer state. No PHY/clock/PMIC writes. */
int ahv_musb_pio_prepare(AhvMusbPio *);
AhvUsbTransport ahv_musb_pio_transport(AhvMusbPio *);
int ahv_musb_pio_poll(AhvMusbPio *);
/* Caller first disconnects/deactivates/drains stock requests, then stops PIO
 * before giving up its PHY/clock lease. This does not free stock requests. */
int ahv_musb_pio_stop(AhvMusbPio *);
const AhvMusbPioReport *ahv_musb_pio_report(AhvMusbPio *);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE != 0 && AHV_USB_EP0_TRACE != 1
#error AHV_USB_EP0_TRACE must be zero or one
#endif
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
/* Trial-only first-event retention with separate last-event/error evidence.
 * The original first 512 rows and ABI 1 envelope stay intact. Cached CSR observations
 * carry their own timestamp. SNAPSHOT adds finite INDEX/CSR0 reads at three
 * boundaries, never FIFO or interrupt-latch reads. Sources distinguish a read
 * from an issued command whose silicon outcome may be unknown on error. */
enum {
    AHV_EP0_TRACE_CAPACITY=512,AHV_EP0_TRACE_TAIL_CAPACITY=64,AHV_MUSB_PACKET_TRACE_CAPACITY=8,
    AHV_EP0_TRACE_READ=1,AHV_EP0_TRACE_COMMAND,AHV_EP0_TRACE_FIRST_ERROR,
    AHV_EP0_TRACE_FLUSH_ENTER,AHV_EP0_TRACE_FLUSH_GUARD,AHV_EP0_TRACE_FLUSH_EXIT,
    AHV_EP0_TRACE_CANCEL_ENTER,AHV_EP0_TRACE_CANCEL_EXIT,
    AHV_EP0_TRACE_SETUP,AHV_EP0_TRACE_DISPATCH_ENTER,AHV_EP0_TRACE_DISPATCH_EXIT,
    AHV_EP0_TRACE_NEXT_IN,AHV_EP0_TRACE_FIFO_READ,AHV_EP0_TRACE_FIFO_WRITE,
    AHV_EP0_TRACE_SEND_EXIT,AHV_EP0_TRACE_NEXT_POLL,AHV_EP0_TRACE_PENDING,
    AHV_EP0_TRACE_ACK_DECISION,AHV_EP0_TRACE_ACK_EXIT,AHV_EP0_TRACE_RESET,
    AHV_EP0_TRACE_ADDRESS_STAGE,AHV_EP0_TRACE_ADDRESS_APPLY,
    AHV_EP0_TRACE_SNAPSHOT,
    AHV_EP0_TRACE_BULK_CSR,AHV_EP0_TRACE_BULK_GUARD,
    AHV_EP0_TRACE_BULK_FIFO_READ,AHV_EP0_TRACE_BULK_FIFO_WRITE,
    AHV_EP0_TRACE_BULK_NEXT_IN,AHV_EP0_TRACE_BULK_OUT,AHV_EP0_TRACE_BULK_ACK,
    AHV_EP0_TRACE_SOURCE_READ8=1,AHV_EP0_TRACE_SOURCE_READ16,
    AHV_EP0_TRACE_SOURCE_WRITE8,AHV_EP0_TRACE_SOURCE_WRITE16,
    AHV_EP0_TRACE_SOURCE_STATE,AHV_EP0_TRACE_SOURCE_SAVED_SETUP,
    AHV_EP0_TRACE_SOURCE_FIFO_COUNT
};
/* ABI 1 rows retain their 80-byte layout and original kind numbers. SNAPSHOT
 * is kind 23; aux = (boundary << 8) | operation. Selected observations use
 * operation 0: source READ8/reg INDEX gives the fresh selected endpoint;
 * source READ16/reg CSR0 gives its fresh CSR, only after successful INDEX=0.
 * RESET_ENTRY also records SAVE/SELECT/RESTORE INDEX with operations 1/2/3.
 * Successful CSR reads refresh csr/csr_ticks; failed reads have value_valid=0
 * and preserve the prior cache. Issued INDEX writes have value_valid=1 even
 * on error. A failed observer is not FIRST_ERROR; failed mandatory restoration
 * is. No wait, repair, FIFO operation, or extra interrupt-latch read is added. */
/* Original bulk observations append kinds 24..30. aux low byte is the real
 * endpoint address. BULK_CSR is an already-performed selected TXCSR/RXCSR
 * read: value is its observed value, reg its actual offset; unchanged good
 * reads are suppressed per endpoint/direction. BULK_GUARD carries that CSR
 * and the existing rejecting bit mask in aux>>8. FIFO_READ/WRITE carry the
 * actual copied count and expected count in aux>>8, with FIFO offset in reg.
 * NEXT_IN carries returned bytes only on success (valid=0 on error), and its
 * supplied capacity in aux>>8. OUT/ACK carry supplied packet bytes (valid=1),
 * also in aux>>8. Sink NOT_READY rows are suppressed. All result values are
 * actual operation/guard results; FIRST_ERROR provenance remains unchanged.
 * No new bus read or callback is performed. csr/csr_ticks remain EP0's cache,
 * not the nonzero endpoint's CSR; its value/reg/aux identify the bulk sample. */
enum {
    AHV_EP0_TRACE_BOUNDARY_SERVICE_RX=1,AHV_EP0_TRACE_BOUNDARY_IN_SEND,
    AHV_EP0_TRACE_BOUNDARY_RESET_ENTRY,
    AHV_EP0_TRACE_SNAPSHOT_SELECTED=0,AHV_EP0_TRACE_SNAPSHOT_SAVE=1,
    AHV_EP0_TRACE_SNAPSHOT_SELECT=2,AHV_EP0_TRACE_SNAPSHOT_RESTORE=3
};
typedef struct {
    uint64_t ticks,csr_ticks;
    uint32_t sequence,poll,control_generation,in_generation,out_generation;
    uint32_t value,aux,state;
    int32_t result,error;
    uint16_t kind,source,reg,stage,csr,length,in_bytes,out_bytes,packet_bytes;
    uint8_t value_valid,csr_valid,address,pending_address;
} AhvMusbEp0TraceEvent;
typedef struct {
    uint32_t abi_version,bytes,capacity,count,attempted,overflow,frozen;
    AhvMusbEp0TraceEvent events[AHV_EP0_TRACE_CAPACITY];
} AhvMusbEp0Trace;
/* Supplemental ABI 1 storage: rows retain their unchanged 80-byte layout.
 * next is the next overwrite slot; the oldest row is (next-count) modulo
 * capacity. FIRST_ERROR is copied once even when the head/tail lose it.
 * The paired original trace.frozen controls every write to both captures. */
typedef struct {
    uint32_t abi_version,bytes,capacity,count,next,first_error_valid;
    AhvMusbEp0TraceEvent first_error;
    AhvMusbEp0TraceEvent events[AHV_EP0_TRACE_TAIL_CAPACITY];
} AhvMusbEp0TraceTail;
/* First eight successful expected1..64/copied-exact bulk FIFO operations only.
 * Same operation's existing event sequence/tick, not a fresh wire timestamp.
 * direction0 is FIFO read,1 is FIFO write/publication; write is not an ACK.
 * Resets retain these records; a new PIO init clears them. No extra bus read.
 * Header attempted/overflow count eligible operations, not all USB packets. */
typedef struct {
    uint64_t ticks;
    uint32_t sequence,poll,control_generation,endpoint_generation;
    uint16_t length;
    uint8_t endpoint,direction;
    uint8_t data[64];
} AhvMusbPacketTraceEvent;
typedef struct {
    uint32_t abi_version,bytes,capacity,count,attempted,overflow;
    AhvMusbPacketTraceEvent events[AHV_MUSB_PACKET_TRACE_CAPACITY];
} AhvMusbPacketTrace;
/* One native PIO owner. Call under its existing serialization, then dump the
 * frozen RAM outside the gate/poll. This call performs no I/O or callback. */
const AhvMusbEp0Trace *ahv_musb_pio_ep0_trace_freeze(void);
/* Read the paired supplemental capture under the same serialization only
 * after freeze; NULL before freeze. This getter performs no I/O or callback. */
const AhvMusbEp0TraceTail *ahv_musb_pio_ep0_trace_tail(void);
/* Same freeze/serialization contract as the paired tail. NULL before freeze. */
const AhvMusbPacketTrace *ahv_musb_pio_packet_trace(void);
#endif
#endif
