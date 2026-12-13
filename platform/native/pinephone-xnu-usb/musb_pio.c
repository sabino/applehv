/* SPDX-License-Identifier: MIT */
/* Original finite packet state machine. Numeric register facts only:
 * https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c
 * https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_regs.h
 * No Linux implementation is included or translated. IN completion waits for
 * a real interrupt and cleared packet-ready bit; loading a FIFO is not ACK. */
#include "musb_pio.h"
enum {
    POWER=0x40,DEVCTL=0x41,INDEX=0x42,VEND0=0x43,INTRTX=0x44,INTRRX=0x46,
    INTRTXE=0x48,INTRRXE=0x4a,INTRUSB=0x4c,INTRUSBE=0x50,
    TXMAXP=0x80,CSR0=0x82,TXCSR=0x82,RXMAXP=0x84,RXCSR=0x86,RXCOUNT=0x88,
    TXTYPE=0x8c,TXINTERVAL=0x8d,RXTYPE=0x8e,RXINTERVAL=0x8f,
    TXFIFOSZ=0x90,TXFIFOADD=0x92,RXFIFOSZ=0x94,RXFIFOADD=0x96,FADDR=0x98,
    SOFTCONN=0x40,HSENAB=0x20,HSMODE=0x10,
    USB_SUSPEND=1,USB_RESUME=2,USB_RESET=4,USB_DISCONNECT=0x20,
    C_RX=1,C_TX=2,C_SENTSTALL=4,C_END=8,C_SETUPEND=0x10,C_STALL=0x20,
    C_SERVICE_RX=0x40,C_SERVICE_SETUP=0x80,C_FLUSH=0x100,
    T_READY=1,T_NOTEMPTY=2,T_UNDERRUN=4,T_FLUSH=8,T_STALL=0x10,T_SENTSTALL=0x20,
    T_TOGGLE=0x40,T_INCOMPLETE=0x80,T_MODE=0x2000,T_WZC=0xa6,
    R_READY=1,R_FULL=2,R_OVERRUN=4,R_DATAERROR=8,R_FLUSH=0x10,R_STALL=0x20,
    R_SENTSTALL=0x40,R_TOGGLE=0x80,R_INCOMPLETE=0x100,R_WZC=0x45
};
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
_Static_assert(sizeof(AhvMusbEp0TraceEvent)==80,"Keep trace ABI 1 event size");
_Static_assert(sizeof(AhvMusbEp0Trace)==40992,"Keep original trace ABI 1 envelope");
_Static_assert(sizeof(AhvMusbEp0TraceTail)==5224,"Bound supplemental retained evidence");
_Static_assert(sizeof(AhvMusbPacketTraceEvent)==96,"Bound first-packet record");
_Static_assert(sizeof(AhvMusbPacketTrace)==792,"Bound first-packet capture");
static AhvMusbEp0Trace trace;
static AhvMusbEp0TraceTail trace_tail;
static AhvMusbPacketTrace packet_trace;
static AhvMusbPio *trace_owner;
static uint16_t trace_bulk_csr[AHV_USB_QUEUES],trace_bulk_valid;
static uint64_t trace_csr_ticks;
static uint32_t trace_send_poll,trace_milestones;
static uint32_t trace_nextin_generation,trace_ack_bits,trace_error_value;
static unsigned trace_error_source,trace_error_reg;
static uint16_t trace_csr,trace_tx,trace_rx;
static uint8_t trace_usb,trace_index,trace_csr_valid,trace_latch_valid,trace_next_csr,trace_next_poll;
static uint8_t trace_nextin_seen,trace_ack_seen,trace_error_valid;
#ifdef AHV_USB_EP0_TRACE_HOST_TEST
extern uint64_t ahv_musb_ep0_trace_test_counter(void);
#define trace_counter ahv_musb_ep0_trace_test_counter
#else
static uint64_t trace_counter(void)
{
    uint32_t lo,hi;__asm__ volatile("mrrc p15,0,%0,%1,c14":"=r"(lo),"=r"(hi));
    return ((uint64_t)hi<<32)|lo;
}
#endif
static void trace_event(AhvMusbPio *p,unsigned kind,unsigned source,unsigned reg,
                        int valid,uint32_t value,uint32_t aux,int rc)
{
    if(trace_owner!=p || trace.frozen)return;
    ++trace.attempted;
    AhvMusbEp0TraceEvent *last=&trace_tail.events[trace_tail.next];
    AhvMusbEp0TraceEvent *e=last;
    if(trace.count<AHV_EP0_TRACE_CAPACITY)e=&trace.events[trace.count++];
    else ++trace.overflow;
    AhvMusbPioEndpoint *in=&p->endpoints[AHV_USB_ENDPOINTS],*out=&p->endpoints[0];
    *e=(AhvMusbEp0TraceEvent){.ticks=trace_counter(),.csr_ticks=trace_csr_ticks,
        .sequence=trace.attempted,.poll=p->report.polls,
        .control_generation=p->control_generation,.in_generation=in->generation,
        .out_generation=out->generation,.value=value,.aux=aux,.result=rc,.error=p->error,
        .kind=(uint16_t)kind,.source=(uint16_t)source,.reg=(uint16_t)reg,
        .stage=p->ep0_stage,.csr=trace_csr,.length=p->control_length,
        .in_bytes=p->control_in,.out_bytes=p->control_out,.packet_bytes=in->packet_bytes,
        .value_valid=(uint8_t)valid,.csr_valid=trace_csr_valid,
        .address=p->address,.pending_address=p->pending_address,
        .state=(uint32_t)(p->ep0_hold_rx | (p->dispatching_setup<<1) |
            (p->preserve_setup<<2) | (in->pending<<3) | (out->pending<<4) |
            (in->halted<<5) | (out->halted<<6) | (p->resetting<<7) |
            (p->status_ack<<8) | (p->ep0_final<<9) | (p->polling<<10) |
            (p->connected<<11) | (p->initialized<<12))};
    if(e!=last)*last=*e;
    if(trace_tail.count<AHV_EP0_TRACE_TAIL_CAPACITY)++trace_tail.count;
    trace_tail.next=(trace_tail.next+1u)%AHV_EP0_TRACE_TAIL_CAPACITY;
    if(kind==AHV_EP0_TRACE_FIRST_ERROR && !trace_tail.first_error_valid) {
        trace_tail.first_error=*e;trace_tail.first_error_valid=1;
    }
}
#define TRACE(p,kind,source,reg,valid,value,aux,rc) \
    trace_event(p,kind,source,reg,valid,value,aux,rc)
#define TRACE_STATE(p,kind,value,aux,rc) \
    TRACE(p,kind,AHV_EP0_TRACE_SOURCE_STATE,0,1,value,aux,rc)
static void trace_read(AhvMusbPio *p,unsigned source,unsigned reg,int valid,
                       uint32_t value,int rc)
{
    uint8_t bit=reg==INTRUSB?1:reg==INTRTX?2:4;
    uint32_t previous=reg==INTRUSB?trace_usb:reg==INTRTX?trace_tx:trace_rx;
    if(rc || !(trace_latch_valid&bit) || value || previous!=value)
        TRACE(p,AHV_EP0_TRACE_READ,source,reg,valid,value,0,rc);
    if(valid) {
        trace_latch_valid|=bit;
        if(reg==INTRUSB)trace_usb=(uint8_t)value;
        else if(reg==INTRTX)trace_tx=(uint16_t)value;
        else trace_rx=(uint16_t)value;
    }
}
static void trace_csr_read(AhvMusbPio *p,uint16_t value,int rc)
{
    int changed=!trace_csr_valid || value!=trace_csr || trace_next_csr;
    if(!rc) {trace_csr=value;trace_csr_valid=1;trace_csr_ticks=trace_counter();}
    if(rc || changed)
        TRACE(p,AHV_EP0_TRACE_READ,AHV_EP0_TRACE_SOURCE_READ16,CSR0,!rc,
              rc?0:value,0,rc);
    trace_next_csr=0;
}
static void trace_poll(AhvMusbPio *p)
{
    if(trace_next_poll && p->report.polls>trace_send_poll) {
        trace_next_poll=0;TRACE_STATE(p,AHV_EP0_TRACE_NEXT_POLL,trace_send_poll,0,0);
    }
    if(p->endpoints[AHV_USB_ENDPOINTS].pending) {
        uint32_t age=p->report.polls-trace_send_poll;
        const uint32_t milestones[3]={64,256,1024};
        for(unsigned i=0;i<3;++i)if(age>=milestones[i] && !(trace_milestones&(1u<<i))) {
            trace_milestones|=1u<<i;
            TRACE_STATE(p,AHV_EP0_TRACE_PENDING,age,milestones[i],0);
        }
    }
}
static void trace_setup(AhvMusbPio *p,const uint8_t *setup)
{
    uint32_t a=0,b=0;
    for(unsigned i=0;i<4;++i) {a|=(uint32_t)setup[i]<<(8u*i);b|=(uint32_t)setup[4+i]<<(8u*i);}
    TRACE(p,AHV_EP0_TRACE_SETUP,AHV_EP0_TRACE_SOURCE_SAVED_SETUP,0,1,a,b,0);
}
static void trace_ack(AhvMusbPio *p,uint16_t csr,int tx,int status_pending)
{
    AhvMusbPioEndpoint *e=&p->endpoints[AHV_USB_ENDPOINTS];
    uint32_t bits=(uint32_t)((!!tx) | (e->pending<<1) | (!!(csr&C_TX)<<2) |
        (e->halted<<3) | (!!status_pending<<4));
    if(!trace_ack_seen || tx || bits!=trace_ack_bits)
        TRACE_STATE(p,AHV_EP0_TRACE_ACK_DECISION,bits,csr,0);
    trace_ack_seen=1;trace_ack_bits=bits;
}
static void trace_operation(unsigned source,unsigned reg,int valid,uint32_t value)
{trace_error_source=source;trace_error_reg=reg;trace_error_valid=(uint8_t)valid;trace_error_value=value;}
static void trace_bulk_read(AhvMusbPio *p,uint8_t address,unsigned reg,uint16_t value,int rc)
{
    if(trace_owner!=p || trace.frozen)return;
    unsigned i=(address&15u)+(reg==TXCSR?AHV_USB_ENDPOINTS:0u);
    if(i>=AHV_USB_QUEUES)return;
    unsigned bit=1u<<i;
    if(rc || !(trace_bulk_valid&bit) || trace_bulk_csr[i]!=value)
        TRACE(p,AHV_EP0_TRACE_BULK_CSR,AHV_EP0_TRACE_SOURCE_READ16,reg,!rc,
              rc?0:value,address,rc);
    if(!rc) {trace_bulk_csr[i]=value;trace_bulk_valid=(uint16_t)(trace_bulk_valid|bit);}
}
static void trace_packet(AhvMusbPio *p,uint8_t address,unsigned direction,
                         const uint8_t *bytes,uint32_t expected,uint32_t copied)
{
    if(trace_owner!=p || trace.frozen || !expected || expected>64 || copied!=expected)return;
    ++packet_trace.attempted;
    if(packet_trace.count==AHV_MUSB_PACKET_TRACE_CAPACITY) {++packet_trace.overflow;return;}
    /* Called immediately after this operation's existing FIFO trace, within
     * the sole serialized PIO owner. Reuse that exact timestamp/sequence. */
    const AhvMusbEp0TraceEvent *e=&trace_tail.events[
        (trace_tail.next+AHV_EP0_TRACE_TAIL_CAPACITY-1u)%AHV_EP0_TRACE_TAIL_CAPACITY];
    unsigned i=(address&15u)+((address&0x80u)?AHV_USB_ENDPOINTS:0u);
    AhvMusbPacketTraceEvent *r=&packet_trace.events[packet_trace.count++];
    *r=(AhvMusbPacketTraceEvent){.ticks=e->ticks,.sequence=e->sequence,.poll=e->poll,
        .control_generation=p->control_generation,.endpoint_generation=p->endpoints[i].generation,
        .length=(uint16_t)expected,.endpoint=address,.direction=(uint8_t)direction};
    for(unsigned n=0;n<expected;++n)r->data[n]=bytes[n];
}
/* Called only inside an already selected EP0 window. Read failures and an
 * unexpected INDEX are evidence, not a reason to change the packet protocol.
 * Raw callbacks deliberately leave FIRST_ERROR operation provenance alone. */
static void trace_selected_snapshot(AhvMusbPio *p,unsigned boundary)
{
    if(trace_owner!=p || trace.frozen)return;
    uint8_t index=0;uint16_t csr=0;
    int rc=p->ops.read8(p->ops.context,INDEX,&index);
    if(!rc)trace_index=index;
    TRACE(p,AHV_EP0_TRACE_SNAPSHOT,AHV_EP0_TRACE_SOURCE_READ8,INDEX,!rc,
          rc?0:index,boundary<<8,rc);
    if(rc || index)return;
    rc=p->ops.read16(p->ops.context,CSR0,&csr);
    if(!rc) {trace_csr=csr;trace_csr_valid=1;trace_csr_ticks=trace_counter();}
    TRACE(p,AHV_EP0_TRACE_SNAPSHOT,AHV_EP0_TRACE_SOURCE_READ16,CSR0,!rc,
          rc?0:csr,boundary<<8,rc);
}
const AhvMusbEp0Trace *ahv_musb_pio_ep0_trace_freeze(void)
{trace.frozen=1;return &trace;}
const AhvMusbEp0TraceTail *ahv_musb_pio_ep0_trace_tail(void)
{return trace.frozen?&trace_tail:0;}
const AhvMusbPacketTrace *ahv_musb_pio_packet_trace(void)
{return trace.frozen?&packet_trace:0;}
#else
#define TRACE(...) ((void)0)
#define TRACE_STATE(...) ((void)0)
#endif
static int index_of(uint8_t ep)
{
    if((ep&0x70u) || (ep&15u)>=AHV_USB_ENDPOINTS)return -1;
    return (ep&15u)+((ep&0x80u)?AHV_USB_ENDPOINTS:0);
}
static int failure(AhvMusbPio *p,int rc)
{
    if(rc && !p->error) {
        p->error=rc;
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        TRACE(p,AHV_EP0_TRACE_FIRST_ERROR,trace_error_source,trace_error_reg,
              trace_error_valid,trace_error_value,0,rc);
#endif
    }
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    trace_operation(AHV_EP0_TRACE_SOURCE_STATE,0,1,0);
#endif
    return rc;
}
static int r8(AhvMusbPio *p,unsigned reg,uint8_t *value)
{
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    int rc=p->ops.read8(p->ops.context,(uint16_t)reg,value);
    if(reg==INDEX && !rc)trace_index=*value;
    if(reg==INTRUSB)trace_read(p,AHV_EP0_TRACE_SOURCE_READ8,reg,!rc,rc?0:*value,rc);
    else if(reg==FADDR)TRACE(p,AHV_EP0_TRACE_READ,AHV_EP0_TRACE_SOURCE_READ8,reg,!rc,rc?0:*value,0,rc);
    trace_operation(AHV_EP0_TRACE_SOURCE_READ8,reg,!rc,rc?0:*value);return failure(p,rc);
#else
    return failure(p,p->ops.read8(p->ops.context,(uint16_t)reg,value));
#endif
}
static int r16(AhvMusbPio *p,unsigned reg,uint16_t *value)
{
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    int rc=p->ops.read16(p->ops.context,(uint16_t)reg,value);
    if(reg==INTRTX || reg==INTRRX)
        trace_read(p,AHV_EP0_TRACE_SOURCE_READ16,reg,!rc,rc?0:*value,rc);
    else if(!trace_index && reg==CSR0)trace_csr_read(p,rc?0:*value,rc);
    else if(!trace_index && reg==RXCOUNT)
        TRACE(p,AHV_EP0_TRACE_READ,AHV_EP0_TRACE_SOURCE_READ16,reg,!rc,rc?0:*value,0,rc);
    trace_operation(AHV_EP0_TRACE_SOURCE_READ16,reg,!rc,rc?0:*value);return failure(p,rc);
#else
    return failure(p,p->ops.read16(p->ops.context,(uint16_t)reg,value));
#endif
}
static int w8(AhvMusbPio *p,unsigned reg,uint8_t value)
{
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    int rc=p->ops.write8(p->ops.context,(uint16_t)reg,value);
    if(reg==INDEX && !rc)trace_index=value;
    if(reg==INTRUSB || reg==FADDR)
        TRACE(p,AHV_EP0_TRACE_COMMAND,AHV_EP0_TRACE_SOURCE_WRITE8,reg,1,value,0,rc);
    trace_operation(AHV_EP0_TRACE_SOURCE_WRITE8,reg,1,value);return failure(p,rc);
#else
    return failure(p,p->ops.write8(p->ops.context,(uint16_t)reg,value));
#endif
}
static int w16(AhvMusbPio *p,unsigned reg,uint16_t value)
{
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    int rc=p->ops.write16(p->ops.context,(uint16_t)reg,value);
    if(reg==INTRTX || reg==INTRRX)
        TRACE(p,AHV_EP0_TRACE_COMMAND,AHV_EP0_TRACE_SOURCE_WRITE16,reg,1,value,0,rc);
    else if(!trace_index && reg==CSR0) {
        TRACE(p,AHV_EP0_TRACE_COMMAND,AHV_EP0_TRACE_SOURCE_WRITE16,reg,1,value,0,rc);
        trace_next_csr=1;
    }
    trace_operation(AHV_EP0_TRACE_SOURCE_WRITE16,reg,1,value);return failure(p,rc);
#else
    return failure(p,p->ops.write16(p->ops.context,(uint16_t)reg,value));
#endif
}
static int selected_read(AhvMusbPio *p,uint8_t ep,unsigned reg,uint16_t *value)
{
    uint8_t before;
    int rc=r8(p,INDEX,&before);if(rc)return rc;
    rc=w8(p,INDEX,ep&15u);
    if(!rc) {
        rc=r16(p,reg,value);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        if((ep&15u) && (reg==TXCSR || reg==RXCSR))
            trace_bulk_read(p,ep,reg,rc?0:*value,rc);
#endif
    }
    int restore=w8(p,INDEX,before);return rc?rc:restore;
}
static int selected_write(AhvMusbPio *p,uint8_t ep,unsigned reg,uint16_t value)
{
    uint8_t before;
    int rc=r8(p,INDEX,&before);if(rc)return rc;
    rc=w8(p,INDEX,ep&15u);
    if(!rc) {
        rc=w16(p,reg,value);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        if(!rc && !(ep&15u) && reg==CSR0 && !(value&C_FLUSH)) {
            if((value&C_TX) && p->ep0_stage==AHV_MUSB_EP0_IN)
                trace_selected_snapshot(p,AHV_EP0_TRACE_BOUNDARY_IN_SEND);
            else if((value&C_SERVICE_RX) && p->ep0_stage==AHV_MUSB_EP0_IN)
                trace_selected_snapshot(p,AHV_EP0_TRACE_BOUNDARY_SERVICE_RX);
        }
#endif
    }
    int restore=w8(p,INDEX,before);return rc?rc:restore;
}
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
static int trace_reset_snapshot(AhvMusbPio *p)
{
    if(trace_owner!=p || trace.frozen)return 0;
    unsigned aux=AHV_EP0_TRACE_BOUNDARY_RESET_ENTRY<<8;
    uint8_t before=0;
    int rc=p->ops.read8(p->ops.context,INDEX,&before);
    TRACE(p,AHV_EP0_TRACE_SNAPSHOT,AHV_EP0_TRACE_SOURCE_READ8,INDEX,!rc,
          rc?0:before,aux|AHV_EP0_TRACE_SNAPSHOT_SAVE,rc);
    if(rc)return 0; /* No selection was changed. */
    rc=p->ops.write8(p->ops.context,INDEX,0);
    if(!rc)trace_index=0;
    TRACE(p,AHV_EP0_TRACE_SNAPSHOT,AHV_EP0_TRACE_SOURCE_WRITE8,INDEX,1,
          0,aux|AHV_EP0_TRACE_SNAPSHOT_SELECT,rc);
    if(!rc)trace_selected_snapshot(p,AHV_EP0_TRACE_BOUNDARY_RESET_ENTRY);
    int restore=p->ops.write8(p->ops.context,INDEX,before);
    if(!restore)trace_index=before;
    TRACE(p,AHV_EP0_TRACE_SNAPSHOT,AHV_EP0_TRACE_SOURCE_WRITE8,INDEX,1,
          before,aux|AHV_EP0_TRACE_SNAPSHOT_RESTORE,restore);
    if(restore) {
        trace_operation(AHV_EP0_TRACE_SOURCE_WRITE8,INDEX,1,before);
        return failure(p,restore); /* Never continue with an unknown window. */
    }
    return 0;
}
#endif
static int available(AhvMusbPio *p)
{
    if(!p || !p->initialized || !p->ops.ready(p->ops.context))return AHV_USB_NOT_READY;
    return p->error?p->error:0;
}
static int set_address(AhvMusbPio *p,uint8_t value)
{
    uint8_t before,actual=0;
    int rc=r8(p,INDEX,&before);if(rc)return rc;
    rc=w8(p,INDEX,0);
    if(!rc)rc=w8(p,FADDR,value);
    if(!rc)rc=r8(p,FADDR,&actual);
    int restore=w8(p,INDEX,before);
    if(!rc && actual!=value)rc=failure(p,AHV_USB_IO);
    if(!rc && !restore)p->address=value;
    TRACE(p,AHV_EP0_TRACE_ADDRESS_APPLY,AHV_EP0_TRACE_SOURCE_STATE,0,
          !rc && !restore,value,actual,rc?rc:restore);
    return rc?rc:restore;
}
static int flush(void *context,uint8_t address)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0)return AHV_USB_ARGUMENT;
    if(rc)return rc;
    unsigned ep=address&15u;
    if(!ep) {
        TRACE_STATE(p,AHV_EP0_TRACE_FLUSH_ENTER,address,0,0);
        int preserve_rx=p->preserve_setup || p->dispatching_setup;
        if(preserve_rx) {
            /* A saved, held SETUP owns the shared EP0 FIFO. FLUSHFIFO
             * clears RXPKTRDY too, even without SERVICE_RX. Only retire
             * obsolete software work when hardware has no TX packet.
             * Inconsistent state needs recovery, not speculative CSR writes. */
            uint16_t csr=0;
            rc=selected_read(p,0,CSR0,&csr);
            TRACE(p,AHV_EP0_TRACE_FLUSH_GUARD,AHV_EP0_TRACE_SOURCE_STATE,CSR0,!rc,csr,0,rc);
            if(rc)return rc;
            if(!(csr&C_RX) || (csr&(C_TX|C_SETUPEND)) ||
               (p->dispatching_setup && ((csr&(C_END|C_STALL|C_SENTSTALL)) ||
                !p->ep0_hold_rx || p->endpoints[0].halted ||
                p->endpoints[AHV_USB_ENDPOINTS].halted ||
                p->endpoints[0].pending || p->endpoints[AHV_USB_ENDPOINTS].pending ||
                (p->ep0_stage!=AHV_MUSB_EP0_IN &&
                 p->ep0_stage!=AHV_MUSB_EP0_OUT &&
                 p->ep0_stage!=AHV_MUSB_EP0_WAIT_STATUS_IN))))
                return failure(p,AHV_USB_IO);
        }
        /* The stock family cancels EP80 before submitting a GET_DESCRIPTOR
         * response. During this SETUP callback it owns queue cancellation,
         * not cancellation of the SETUP we just admitted. Outside that narrow
         * callback, abort still invalidates the entire control transaction. */
        if(!p->dispatching_setup) {
            ++p->control_generation;p->ep0_stage=AHV_MUSB_EP0_IDLE;p->ep0_hold_rx=0;
        }
        p->endpoints[0].pending=p->endpoints[AHV_USB_ENDPOINTS].pending=0;
        ++p->endpoints[0].generation;++p->endpoints[AHV_USB_ENDPOINTS].generation;
        if(preserve_rx) {TRACE_STATE(p,AHV_EP0_TRACE_FLUSH_EXIT,address,1,0);return 0;}
        uint16_t command=(uint16_t)(C_FLUSH|C_SERVICE_SETUP|(preserve_rx?0:C_SERVICE_RX));
        rc=selected_write(p,0,CSR0,command);
        if(!rc)rc=selected_write(p,0,CSR0,command);
        if(!rc)rc=w16(p,INTRTX,1);
        uint16_t after=0;
        if(!rc)rc=selected_read(p,0,CSR0,&after);
        if(!rc && (after&(C_TX|C_SETUPEND|(preserve_rx?0:C_RX))))
            rc=failure(p,AHV_USB_IO);
        TRACE_STATE(p,AHV_EP0_TRACE_FLUSH_EXIT,address,after,rc);
        return rc;
    }
    AhvMusbPioEndpoint *e=&p->endpoints[i];++e->generation;
    e->pending=e->retry=e->rx_held=0;
    uint16_t value=(address&0x80u)?T_MODE|T_FLUSH:T_FLUSH;
    unsigned reg=(address&0x80u)?TXCSR:RXCSR;
    if(!(address&0x80u))value=R_FLUSH;
    if(e->halted)value|=(address&0x80u)?T_STALL:R_STALL;
    rc=selected_write(p,address,reg,value);
    if(!rc)rc=selected_write(p,address,reg,value);
    if(!rc)rc=w16(p,(address&0x80u)?INTRTX:INTRRX,(uint16_t)(1u<<ep));
    uint16_t after=0;
    if(!rc)rc=selected_read(p,address,reg,&after);
    if(!rc && (after&((address&0x80u)?T_READY|T_NOTEMPTY:R_READY)))rc=failure(p,AHV_USB_IO);
    return rc;
}
static int ready(void *context)
{AhvMusbPio *p=context;return available(p)==0;}
static int cable(void *context)
{AhvMusbPio *p=context;return p && p->ops.cable(p->ops.context);}
static int speed(void *context)
{AhvMusbPio *p=context;return p && !available(p)?p->speed:-1;}
static int connect(void *context,int on)
{
    AhvMusbPio *p=context;
    if(!p || (on!=0 && on!=1))return AHV_USB_ARGUMENT;
    if(!p->initialized)
        return !on && !p->connected && !p->connection_uncertain?0:AHV_USB_NOT_READY;
    if(!p->ops.ready(p->ops.context)) {
        p->connection_uncertain=1;
        return AHV_USB_NOT_READY;
    }
    if(on && (p->error || !p->ops.cable(p->ops.context)))return AHV_USB_NOT_READY;
    uint8_t value=(uint8_t)((p->power&~(SOFTCONN|HSENAB))|(on?SOFTCONN:0));
    int rc=w8(p,POWER,value);
    uint8_t actual=0;
    if(!rc)rc=r8(p,POWER,&actual);
    if(!rc && (actual&(SOFTCONN|HSENAB))!=(value&(SOFTCONN|HSENAB)))
        rc=failure(p,AHV_USB_IO);
    if(!rc) {
        p->power=value;p->connected=(uint8_t)on;p->connection_uncertain=0;
    } else {
        /* A rejected/short MMIO operation may still have reached silicon.
         * Retain resources and conservatively report a possible connection. */
        p->connected=1;p->connection_uncertain=1;
    }
    return rc;
}
static int stage_address(void *context,uint8_t value)
{
    AhvMusbPio *p=context;int rc=available(p);
    if(value>127)return AHV_USB_ARGUMENT;
    if(!rc)p->pending_address=value;
    TRACE_STATE(p,AHV_EP0_TRACE_ADDRESS_STAGE,value,0,rc);
    return rc;
}
static int apply_address(void *context,uint8_t value)
{
    AhvMusbPio *p=context;int rc=available(p);
    if(rc)return rc;
    if(value>127 || value!=p->pending_address ||
       (!p->status_ack && !p->resetting && (value || p->address)))return AHV_USB_NOT_READY;
    return set_address(p,value);
}
static int enable(void *context,uint8_t address,uint8_t type,uint16_t mps,uint8_t interval,uint16_t fifo)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0 || !(address&15u) || (type!=2 && type!=3) || mps!=64 || (fifo&7u) ||
       fifo<64 || fifo>AHV_USB_FIFO_BYTES-64)return AHV_USB_UNSUPPORTED;
    if(rc)return rc;
    AhvMusbPioEndpoint *e=&p->endpoints[i];
    if(e->enabled || e->pending || e->rx_held)return AHV_USB_BUSY;
    uint8_t before=0;
    rc=r8(p,INDEX,&before);if(rc)return rc;
    rc=w8(p,INDEX,address&15u);
    if(!rc)rc=w8(p,(address&0x80u)?TXFIFOSZ:RXFIFOSZ,3); /* 8 << 3 = 64, single. */
    if(!rc)rc=w16(p,(address&0x80u)?TXFIFOADD:RXFIFOADD,(uint16_t)(fifo>>3));
    if(!rc)rc=w16(p,(address&0x80u)?TXMAXP:RXMAXP,64);
    /* Peripheral endpoint type comes from the descriptor/CSR; host target/type
     * registers remain zero. These byte registers include sunxi's +2 hole. */
    if(!rc)rc=w8(p,(address&0x80u)?TXTYPE:RXTYPE,0);
    if(!rc)rc=w8(p,(address&0x80u)?TXINTERVAL:RXINTERVAL,0);
    int restore=w8(p,INDEX,before);if(!rc)rc=restore;
    if(rc)return rc;
    e->type=type;e->interval=interval;e->fifo=fifo;e->halted=0;
    rc=flush(p,address);if(rc)return rc;
    rc=selected_write(p,address,(address&0x80u)?TXCSR:RXCSR,
        (address&0x80u)?T_MODE|T_TOGGLE:R_TOGGLE|(type==3?0x1000u:0));
    uint16_t mask=0;
    if(!rc)rc=r16(p,(address&0x80u)?INTRTXE:INTRRXE,&mask);
    if(!rc)rc=w16(p,(address&0x80u)?INTRTXE:INTRRXE,
        (uint16_t)(mask|(1u<<(address&15u))));
    if(!rc)e->enabled=1;
    return rc;
}
static int disable(void *context,uint8_t address)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0 || !(address&15u))return AHV_USB_ARGUMENT;
    if(rc)return rc;
    rc=flush(p,address);if(rc)return rc;
    uint16_t mask=0;
    rc=r16(p,(address&0x80u)?INTRTXE:INTRRXE,&mask);
    if(!rc)rc=w16(p,(address&0x80u)?INTRTXE:INTRRXE,
        (uint16_t)(mask&~(1u<<(address&15u))));
    if(!rc)rc=selected_write(p,address,(address&0x80u)?TXMAXP:RXMAXP,0);
    if(!rc)p->endpoints[i].enabled=0;
    return rc;
}
static int stall(void *context,uint8_t address,int on)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0 || (on!=0 && on!=1))return AHV_USB_ARGUMENT;
    if(rc)return rc;
    uint16_t csr=0;unsigned reg=!(address&15u)?CSR0:(address&0x80u)?TXCSR:RXCSR;
    rc=selected_read(p,address,reg,&csr);if(rc)return rc;
    if(!(address&15u)) {
        if(on) {
            ++p->control_generation;p->ep0_stage=AHV_MUSB_EP0_IDLE;
            /* Reject the control transfer; DATAEND would arm a status stage. */
            csr=(uint16_t)((csr&C_TX)|C_STALL|C_SERVICE_RX);
            p->ep0_hold_rx=0;
        } else {
            csr=(uint16_t)(csr&~(C_STALL|C_SENTSTALL));
            /* A saved new SETUP has already cancelled the old requests. Do
             * not reissue their DATAEND while retaining its RX/FIFO hold.
             * Ordinary halt clearing must keep a live status command. */
            if(p->preserve_setup && !p->dispatching_setup &&
               p->ep0_stage==AHV_MUSB_EP0_IDLE && (csr&C_RX) &&
               !(csr&(C_TX|C_SETUPEND)) &&
               !p->endpoints[0].pending && !p->endpoints[AHV_USB_ENDPOINTS].pending)
                csr=(uint16_t)(csr&~C_END);
        }
        p->endpoints[0].halted=p->endpoints[AHV_USB_ENDPOINTS].halted=(uint8_t)on;
    } else {
        uint16_t bit=(address&0x80u)?T_STALL:R_STALL;
        csr=(uint16_t)(csr|((address&0x80u)?T_WZC:R_WZC));
        csr=(uint16_t)(on?(csr|bit):(csr&~bit));
        p->endpoints[i].halted=(uint8_t)on;
        if(!on && p->endpoints[i].pending)p->endpoints[i].retry=1;
    }
    return selected_write(p,address,reg,csr);
}
static int halted(void *context,uint8_t address)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0)return AHV_USB_ARGUMENT;
    if(rc)return rc;
    uint16_t csr=0;
    rc=selected_read(p,address,!(address&15u)?CSR0:(address&0x80u)?TXCSR:RXCSR,&csr);
    return rc?rc:!!(csr&(!(address&15u)?C_STALL:(address&0x80u)?T_STALL:R_STALL));
}
static int toggle(void *context,uint8_t address)
{
    AhvMusbPio *p=context;int i=index_of(address),rc=available(p);
    if(i<0)return AHV_USB_ARGUMENT;
    if(rc || !(address&15u))return rc;
    uint16_t csr=0;unsigned reg=(address&0x80u)?TXCSR:RXCSR;
    rc=selected_read(p,address,reg,&csr);if(rc)return rc;
    return selected_write(p,address,reg,(uint16_t)(csr|((address&0x80u)?T_WZC|T_TOGGLE:R_WZC|R_TOGGLE)));
}
int ahv_musb_pio_init(AhvMusbPio *p,const AhvMusbPioOps *ops,const AhvMusbPioSink *sink)
{
    if(!p || !ops || !sink || !ops->ready || !ops->cable || !ops->read8 || !ops->read16 ||
       !ops->write8 || !ops->write16 || !ops->read_fifo || !ops->write_fifo ||
       !sink->next_in || !sink->ack_in || !sink->out || !sink->control || !sink->event ||
       !sink->cable || !sink->cancel || !sink->clear_control_halt)return AHV_USB_ARGUMENT;
    *p=(AhvMusbPio){.ops=*ops,.sink=*sink,.speed=-1,
        .report={.abi_version=2,.bytes=sizeof(AhvMusbPioReport)}};
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    trace=(AhvMusbEp0Trace){.abi_version=1,.bytes=sizeof(trace),.capacity=AHV_EP0_TRACE_CAPACITY};
    trace_tail=(AhvMusbEp0TraceTail){.abi_version=1,.bytes=sizeof(trace_tail),
        .capacity=AHV_EP0_TRACE_TAIL_CAPACITY};
    packet_trace=(AhvMusbPacketTrace){.abi_version=1,.bytes=sizeof(packet_trace),
        .capacity=AHV_MUSB_PACKET_TRACE_CAPACITY};
    trace_owner=p;trace_csr_ticks=0;trace_send_poll=trace_milestones=0;
    trace_csr=trace_tx=trace_rx=0;trace_usb=trace_index=trace_csr_valid=trace_latch_valid=0;
    trace_next_csr=trace_next_poll=trace_nextin_seen=trace_ack_seen=0;
    trace_nextin_generation=trace_ack_bits=0;trace_operation(AHV_EP0_TRACE_SOURCE_STATE,0,1,0);
    trace_bulk_valid=0;
    for(unsigned i=0;i<AHV_USB_QUEUES;++i)trace_bulk_csr[i]=0;
#endif
    return 0;
}
int ahv_musb_pio_prepare(AhvMusbPio *p)
{
    if(!p || !p->ops.ready || !p->ops.ready(p->ops.context))return AHV_USB_NOT_READY;
    if(p->initialized)return AHV_USB_BUSY;
    uint8_t devctl=0,power=0;
    int rc=r8(p,DEVCTL,&devctl);if(!rc)rc=r8(p,POWER,&power);
    if(rc)return rc;
    if(devctl&7u)return AHV_USB_NOT_READY; /* No host request/session/mode adoption. */
    p->power=(uint8_t)(power&1u); /* No ISO/HS/resume/reset/soft-connect. */
    p->connected=!!(power&SOFTCONN);p->connection_uncertain=1;
    rc=w8(p,POWER,p->power);
    if(!rc)rc=w8(p,VEND0,0); /* Documented PIO selection, not a DMA engine. */
    if(!rc)rc=w16(p,INTRTXE,1);
    if(!rc)rc=w16(p,INTRRXE,0);
    if(!rc)rc=w8(p,INTRUSBE,USB_RESET|USB_SUSPEND|USB_RESUME|USB_DISCONNECT);
    if(!rc)rc=set_address(p,0);
    if(rc)return rc;
    p->initialized=1;
    rc=flush(p,0);
    for(unsigned n=1;!rc && n<AHV_USB_ENDPOINTS;++n) {
        rc=flush(p,(uint8_t)n);
        if(!rc)rc=flush(p,(uint8_t)(n|0x80u));
        if(!rc)rc=selected_write(p,(uint8_t)n,TXMAXP,0);
        if(!rc)rc=selected_write(p,(uint8_t)n,RXMAXP,0);
    }
    uint8_t usb=0;uint16_t tx=0,rx=0;
    if(!rc)rc=r8(p,INTRUSB,&usb);
    if(!rc)rc=r16(p,INTRTX,&tx);
    if(!rc)rc=r16(p,INTRRX,&rx);
    if(!rc && usb)rc=w8(p,INTRUSB,usb);
    if(!rc && tx)rc=w16(p,INTRTX,tx);
    if(!rc && rx)rc=w16(p,INTRRX,rx);
    if(!rc)rc=r8(p,POWER,&power);
    if(!rc && (power&(SOFTCONN|HSENAB)))rc=failure(p,AHV_USB_IO);
    if(!rc) {p->connected=0;p->connection_uncertain=0;}
    if(rc)p->initialized=0;
    return rc;
}
AhvUsbTransport ahv_musb_pio_transport(AhvMusbPio *p)
{
    return (AhvUsbTransport){p,ready,cable,speed,connect,stage_address,apply_address,
        enable,disable,stall,halted,toggle,flush};
}
static int cancel_control(AhvMusbPio *p)
{
    TRACE_STATE(p,AHV_EP0_TRACE_CANCEL_ENTER,0,0,0);
    ++p->control_generation;p->ep0_stage=AHV_MUSB_EP0_IDLE;
    p->endpoints[0].pending=p->endpoints[AHV_USB_ENDPOINTS].pending=0;
    p->pending_address=p->address;
    int rc=p->sink.cancel(p->sink.context,0x80);
    TRACE_STATE(p,AHV_EP0_TRACE_CANCEL_EXIT,0x80,0,rc);
    if(!rc) {
        rc=p->sink.cancel(p->sink.context,0);
        TRACE_STATE(p,AHV_EP0_TRACE_CANCEL_EXIT,0,0,rc);
    }
    return rc;
}
static int control_setup(AhvMusbPio *p,const uint8_t *setup)
{
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    trace_setup(p,setup);
#endif
    p->preserve_setup=1;
    int rc=cancel_control(p);
    if(!rc)rc=p->sink.clear_control_halt(p->sink.context);
    p->preserve_setup=0;
    if(rc)return failure(p,rc);
    for(unsigned i=0;i<8;++i)p->setup[i]=setup[i];
    p->control_length=(uint16_t)(setup[6]|((uint16_t)setup[7]<<8));
    p->control_in=p->control_out=0;p->ep0_hold_rx=1;
    p->ep0_stage=!p->control_length?AHV_MUSB_EP0_WAIT_STATUS_IN:
        (setup[0]&0x80u)?AHV_MUSB_EP0_IN:AHV_MUSB_EP0_OUT;
    if(!(setup[0]&0x80u) && p->control_length>4096) {
        /* Stock family control descriptor is 4 KiB. Do not let a hostile OUT
         * request reach a larger unverified userland/family buffer. */
        return stall(p,0,1);
    }
    ++p->report.setups;uint32_t generation=p->control_generation;
    p->dispatching_setup=1;
    TRACE_STATE(p,AHV_EP0_TRACE_DISPATCH_ENTER,p->control_length,0,0);
    rc=p->sink.control(p->sink.context,p->setup,1,8);
    p->dispatching_setup=0;
    TRACE_STATE(p,AHV_EP0_TRACE_DISPATCH_EXIT,p->control_length,0,rc);
    if(rc) {
        int stalled=stall(p,0,1);
        return rc==AHV_USB_UNSUPPORTED?stalled:failure(p,rc);
    }
    if(generation!=p->control_generation)return 0;
    if(p->ep0_stage==AHV_MUSB_EP0_IN || p->ep0_stage==AHV_MUSB_EP0_OUT) {
        rc=selected_write(p,0,CSR0,C_SERVICE_RX|C_SENTSTALL);
        if(!rc)p->ep0_hold_rx=0;
    }
    return rc;
}
static int ep0_receive(AhvMusbPio *p,uint16_t csr)
{
    if(!(csr&C_RX) || p->ep0_hold_rx)return 0;
    uint16_t n=0;int rc=selected_read(p,0,RXCOUNT,&n);if(rc)return rc;
    uint8_t bytes[64];
    if(n>sizeof(bytes))return failure(p,AHV_USB_OVERFLOW);
    int new_setup=p->ep0_stage==AHV_MUSB_EP0_IDLE || p->ep0_stage==AHV_MUSB_EP0_STATUS_OUT;
    if(new_setup && n==0 && p->ep0_stage==AHV_MUSB_EP0_STATUS_OUT) {
        p->ep0_stage=AHV_MUSB_EP0_IDLE;
        return selected_write(p,0,CSR0,C_SERVICE_RX|C_SENTSTALL);
    }
    if(new_setup && n!=8) {
        (void)stall(p,0,1);return failure(p,AHV_USB_ARGUMENT);
    }
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    uint32_t copied=p->ops.read_fifo(p->ops.context,0,bytes,n);
    TRACE(p,AHV_EP0_TRACE_FIFO_READ,AHV_EP0_TRACE_SOURCE_FIFO_COUNT,0,1,copied,n,
          copied==n?0:AHV_USB_IO);
    if(copied!=n)return failure(p,AHV_USB_IO);
#else
    if(p->ops.read_fifo(p->ops.context,0,bytes,n)!=n)return failure(p,AHV_USB_IO);
#endif
    if(new_setup)return control_setup(p,bytes);
    if(p->ep0_stage!=AHV_MUSB_EP0_OUT || n>p->control_length-p->control_out) {
        (void)stall(p,0,1);return failure(p,AHV_USB_OVERFLOW);
    }
    p->control_out=(uint16_t)(p->control_out+n);
    int final=n<64 || p->control_out==p->control_length;
    if(final) {p->ep0_stage=AHV_MUSB_EP0_WAIT_STATUS_IN;p->ep0_hold_rx=1;}
    uint32_t generation=p->control_generation;
    rc=p->sink.control(p->sink.context,bytes,0,n);
    if(rc)return failure(p,rc);
    ++p->report.out_packets;p->report.out_bytes+=n;
    if(generation==p->control_generation && !final)
        rc=selected_write(p,0,CSR0,C_SERVICE_RX|C_SENTSTALL);
    return rc;
}
static int ep0_send(AhvMusbPio *p)
{
    AhvMusbPioEndpoint *e=&p->endpoints[AHV_USB_ENDPOINTS];
    if(e->pending || e->halted ||
       (p->ep0_stage!=AHV_MUSB_EP0_IN && p->ep0_stage!=AHV_MUSB_EP0_WAIT_STATUS_IN))return 0;
    uint32_t n=0,generation=p->control_generation;
    int rc=p->sink.next_in(p->sink.context,0x80,e->packet,64,&n);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    if(rc!=AHV_USB_NOT_READY || !trace_nextin_seen || trace_nextin_generation!=generation)
        TRACE(p,AHV_EP0_TRACE_NEXT_IN,AHV_EP0_TRACE_SOURCE_STATE,0,!rc,rc?0:n,64,rc);
    trace_nextin_seen=1;trace_nextin_generation=generation;
#endif
    if(rc==AHV_USB_NOT_READY)return 0;
    if(rc)return failure(p,rc);
    if(generation!=p->control_generation)return 0;
    int status=p->ep0_stage==AHV_MUSB_EP0_WAIT_STATUS_IN;
    if(n>64 || (status && n) || (!status && n>(uint32_t)(p->control_length-p->control_in)))
        return failure(p,AHV_USB_OVERFLOW);
    e->packet_bytes=(uint16_t)n;e->pending=1;
    uint16_t command=p->ep0_hold_rx?C_SERVICE_RX:0;
    if(status) {
        /* Hardware emits IN status when DATAEND services the held final OUT
         * or no-data SETUP. Completion still waits for its real TX interrupt. */
        p->ep0_stage=AHV_MUSB_EP0_STATUS_IN;p->ep0_final=1;command|=C_END;
    } else {
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        uint32_t copied=p->ops.write_fifo(p->ops.context,0,e->packet,n);
        TRACE(p,AHV_EP0_TRACE_FIFO_WRITE,AHV_EP0_TRACE_SOURCE_FIFO_COUNT,0,1,copied,n,
              copied==n?0:AHV_USB_IO);
        if(copied!=n)return failure(p,AHV_USB_IO);
#else
        if(p->ops.write_fifo(p->ops.context,0,e->packet,n)!=n)return failure(p,AHV_USB_IO);
#endif
        p->ep0_final=(uint8_t)(n<64 || p->control_in+n==p->control_length);
        command|=C_TX;if(p->ep0_final)command|=C_END;
    }
    rc=selected_write(p,0,CSR0,(uint16_t)(command|C_SENTSTALL));
    if(!rc)p->ep0_hold_rx=0;
    TRACE_STATE(p,AHV_EP0_TRACE_SEND_EXIT,n,command|C_SENTSTALL,rc);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    if(!rc) {trace_send_poll=p->report.polls;trace_milestones=0;trace_next_poll=1;}
#endif
    return rc;
}
static int ep0(AhvMusbPio *p,int tx_interrupt)
{
    uint16_t csr=0;int rc=selected_read(p,0,CSR0,&csr);if(rc)return rc;
    if(csr&C_SETUPEND) {
        /* Save a coalesced real SETUP before flush/cancellation touches FIFO. */
        uint8_t setup[8];int have=0;uint16_t n=0;
        if(csr&C_RX) {
            rc=selected_read(p,0,RXCOUNT,&n);if(rc)return rc;
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
            uint32_t copied=0;
            if(n==8)copied=p->ops.read_fifo(p->ops.context,0,setup,8);
            if(n==8)TRACE(p,AHV_EP0_TRACE_FIFO_READ,AHV_EP0_TRACE_SOURCE_FIFO_COUNT,0,1,
                         copied,8,copied==8?0:AHV_USB_ARGUMENT);
            if(n!=8 || copied!=8)
#else
            if(n!=8 || p->ops.read_fifo(p->ops.context,0,setup,8)!=8)
#endif
                return failure(p,AHV_USB_ARGUMENT);
            have=1;
        }
        rc=selected_write(p,0,CSR0,C_SERVICE_SETUP|C_SENTSTALL);if(rc)return rc;
        if(have)rc=control_setup(p,setup);
        else rc=cancel_control(p);
        if(rc)return rc;
        return ep0_send(p);
    }
    if(csr&C_SENTSTALL) {
        rc=selected_write(p,0,CSR0,(uint16_t)(csr&~C_SENTSTALL));if(rc)return rc;
        /* A stall interrupt is not a transmit ACK. */
        tx_interrupt=0;
    }
    AhvMusbPioEndpoint *e=&p->endpoints[AHV_USB_ENDPOINTS];
    /* A no-data status command sets DATAEND without TXPKTRDY. An endpoint
     * interrupt while DATAEND remains set cannot prove its status handshake
     * completed, and must never apply the deferred address. Numeric contract:
     * Linux v6.12 musb_gadget_ep0.c, musb_g_ep0_irq DATAEND/status handling. */
    int status_pending=p->ep0_stage==AHV_MUSB_EP0_STATUS_IN && (csr&C_END);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    trace_ack(p,csr,tx_interrupt,status_pending);
#endif
    if(tx_interrupt && e->pending && !(csr&C_TX) && !e->halted && !status_pending) {
        uint16_t n=e->packet_bytes;int status=p->ep0_stage==AHV_MUSB_EP0_STATUS_IN;
        e->pending=0;p->control_in=(uint16_t)(p->control_in+n);
        if(status)p->ep0_stage=AHV_MUSB_EP0_IDLE;
        else if(p->ep0_final)p->ep0_stage=AHV_MUSB_EP0_STATUS_OUT;
        ++p->report.in_acks;p->report.in_bytes+=n;
        p->status_ack=(uint8_t)status;
        rc=p->sink.ack_in(p->sink.context,0x80);p->status_ack=0;
        TRACE_STATE(p,AHV_EP0_TRACE_ACK_EXIT,n,(uint32_t)status,rc);
        if(rc)return failure(p,rc);
        rc=selected_read(p,0,CSR0,&csr);if(rc)return rc;
    }
    rc=ep0_receive(p,csr);if(rc)return rc;
    return ep0_send(p);
}
static int bulk_in(AhvMusbPio *p,uint8_t address,int tx_interrupt)
{
    AhvMusbPioEndpoint *e=&p->endpoints[index_of(address)];
    if(!e->enabled)return 0;
    uint16_t csr=0;int rc=selected_read(p,address,TXCSR,&csr);if(rc)return rc;
    if(csr&T_SENTSTALL) {
        rc=selected_write(p,address,TXCSR,(uint16_t)((csr|T_WZC)&~T_SENTSTALL));
        if(e->pending)e->retry=1;
        tx_interrupt=0;
        if(rc)return rc;
    }
    if(csr&T_INCOMPLETE) {
        TRACE(p,AHV_EP0_TRACE_BULK_GUARD,AHV_EP0_TRACE_SOURCE_STATE,TXCSR,1,csr,
              (T_INCOMPLETE<<8)|address,AHV_USB_IO);
        return failure(p,AHV_USB_IO);
    }
    if(csr&T_UNDERRUN) {
        /* An empty IN token may latch UNDERRUN without a failed packet:
         * TI SPRUGH9A 3.34/Table90. Clear only that WZC status, preserving
         * FIFO/readiness/mode/stall. This is not ACK evidence; the original
         * interrupt+owned pending+!retry+!ready gate below stays unchanged. */
        rc=selected_write(p,address,TXCSR,(uint16_t)((csr|T_WZC)&~T_UNDERRUN));
        TRACE(p,AHV_EP0_TRACE_BULK_GUARD,AHV_EP0_TRACE_SOURCE_STATE,TXCSR,1,csr,
              (T_UNDERRUN<<8)|address,rc); /* rc0: serviced status, not fatal. */
        if(rc)return rc;
        csr=(uint16_t)(csr&~T_UNDERRUN);
    }
    if(e->halted || (csr&T_STALL))return 0;
    if(tx_interrupt && e->pending && !e->retry && !(csr&T_READY)) {
        uint16_t n=e->packet_bytes;e->pending=0;
        ++p->report.in_acks;p->report.in_bytes+=n;
        rc=p->sink.ack_in(p->sink.context,address);
        if(rc!=AHV_USB_NOT_READY)
            TRACE(p,AHV_EP0_TRACE_BULK_ACK,AHV_EP0_TRACE_SOURCE_STATE,0,1,n,
                  ((uint32_t)n<<8)|address,rc);
        if(rc)return failure(p,rc);
        if(!e->enabled)return 0;
        rc=selected_read(p,address,TXCSR,&csr);if(rc)return rc;
    }
    if(csr&T_READY)return 0;
    if(e->pending && !e->retry)return 0; /* No latch: not proof of ACK. */
    if(!e->pending) {
        uint32_t n=0,generation=e->generation;
        rc=p->sink.next_in(p->sink.context,address,e->packet,64,&n);
        if(rc!=AHV_USB_NOT_READY)
            TRACE(p,AHV_EP0_TRACE_BULK_NEXT_IN,AHV_EP0_TRACE_SOURCE_STATE,0,!rc,
                  rc?0:n,(64u<<8)|address,rc);
        if(rc==AHV_USB_NOT_READY)return 0;
        if(rc)return failure(p,rc);
        if(generation!=e->generation || !e->enabled)return 0;
        if(n>64)return failure(p,AHV_USB_OVERFLOW);
        e->packet_bytes=(uint16_t)n;e->pending=1;
    }
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    uint32_t copied=p->ops.write_fifo(p->ops.context,(uint16_t)((address&15u)*4u),
                                     e->packet,e->packet_bytes);
    TRACE(p,AHV_EP0_TRACE_BULK_FIFO_WRITE,AHV_EP0_TRACE_SOURCE_FIFO_COUNT,
          (address&15u)*4u,1,copied,((uint32_t)e->packet_bytes<<8)|address,
          copied==e->packet_bytes?0:AHV_USB_IO);
    trace_packet(p,address,1,e->packet,e->packet_bytes,copied);
    if(copied!=e->packet_bytes)return failure(p,AHV_USB_IO);
#else
    if(p->ops.write_fifo(p->ops.context,(uint16_t)((address&15u)*4u),e->packet,
        e->packet_bytes)!=e->packet_bytes)return failure(p,AHV_USB_IO);
#endif
    rc=selected_write(p,address,TXCSR,T_MODE|T_READY|T_WZC);
    if(!rc)e->retry=0;
    return rc;
}
static int bulk_out(AhvMusbPio *p,uint8_t address)
{
    AhvMusbPioEndpoint *e=&p->endpoints[index_of(address)];
    if(!e->enabled)return 0;
    uint16_t csr=0;int rc=selected_read(p,address,RXCSR,&csr);if(rc)return rc;
    if(csr&(R_OVERRUN|R_DATAERROR|R_INCOMPLETE)) {
        TRACE(p,AHV_EP0_TRACE_BULK_GUARD,AHV_EP0_TRACE_SOURCE_STATE,RXCSR,1,csr,
              ((R_OVERRUN|R_DATAERROR|R_INCOMPLETE)<<8)|address,AHV_USB_IO);
        return failure(p,AHV_USB_IO);
    }
    if(e->halted || (csr&R_STALL) || !(csr&R_READY))return 0;
    if(!e->rx_held) {
        uint16_t n=0;rc=selected_read(p,address,RXCOUNT,&n);if(rc)return rc;
        if(n>64)return failure(p,AHV_USB_OVERFLOW);
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        uint32_t copied=p->ops.read_fifo(p->ops.context,(uint16_t)((address&15u)*4u),e->packet,n);
        TRACE(p,AHV_EP0_TRACE_BULK_FIFO_READ,AHV_EP0_TRACE_SOURCE_FIFO_COUNT,
              (address&15u)*4u,1,copied,((uint32_t)n<<8)|address,copied==n?0:AHV_USB_IO);
        trace_packet(p,address,0,e->packet,n,copied);
        if(copied!=n)return failure(p,AHV_USB_IO);
#else
        if(p->ops.read_fifo(p->ops.context,(uint16_t)((address&15u)*4u),e->packet,n)!=n)
            return failure(p,AHV_USB_IO);
#endif
        e->packet_bytes=n;e->rx_held=1;
    }
    uint32_t generation=e->generation;uint16_t n=e->packet_bytes;
    rc=p->sink.out(p->sink.context,address,e->packet,n);
    if(rc!=AHV_USB_NOT_READY)
        TRACE(p,AHV_EP0_TRACE_BULK_OUT,AHV_EP0_TRACE_SOURCE_STATE,0,1,n,
              ((uint32_t)n<<8)|address,rc);
    if(rc==AHV_USB_NOT_READY)return 0; /* Hold the one received packet intact. */
    if(rc)return failure(p,rc);
    ++p->report.out_packets;p->report.out_bytes+=n;
    if(generation!=e->generation || !e->enabled)return 0;
    e->rx_held=0;
    rc=selected_read(p,address,RXCSR,&csr);if(rc)return rc;
    /* FIFOFull is read-only packet-capacity status, including short packets
     * in our single-packet FIFO (TI SPRUGH9A 3.36, Table 92). Keep it out of
     * the command; preserve WZC fields while servicing the consumed packet. */
    return selected_write(p,address,RXCSR,(uint16_t)((csr|R_WZC)&~(R_READY|R_FULL)));
}
int ahv_musb_pio_poll(AhvMusbPio *p)
{
    int rc=available(p);if(rc)return rc;
    if(p->polling)return AHV_USB_BUSY;
    p->polling=1;++p->report.polls;
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    trace_poll(p);
#endif
    uint8_t usb=0;uint16_t tx=0,rx=0;
    rc=r8(p,INTRUSB,&usb);
    if(!rc)rc=r16(p,INTRTX,&tx);
    if(!rc)rc=r16(p,INTRRX,&rx);
    if(!rc && usb)rc=w8(p,INTRUSB,usb);
    if(!rc && tx)rc=w16(p,INTRTX,tx);
    if(!rc && rx)rc=w16(p,INTRRX,rx);
    p->report.usb_latch=usb;p->report.tx_latch=tx;p->report.rx_latch=rx;
    if(!rc && (usb&USB_RESET)) {
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
        rc=trace_reset_snapshot(p);
#endif
        uint8_t power=0;if(!rc)rc=r8(p,POWER,&power);
        if(!rc && (power&HSMODE))rc=failure(p,AHV_USB_UNSUPPORTED);
        if(!rc)rc=set_address(p,0);
        if(!rc) {
            p->pending_address=0;p->speed=1;++p->report.resets;
            p->resetting=1;TRACE_STATE(p,AHV_EP0_TRACE_RESET,0,power,0);
            rc=p->sink.event(p->sink.context,0);p->resetting=0;
            TRACE_STATE(p,AHV_EP0_TRACE_RESET,1,power,rc);
            tx=rx=0; /* Coalesced old endpoint latches cannot ACK new requests. */
        }
    }
    if(!rc && (usb&USB_DISCONNECT))rc=p->sink.cable(p->sink.context,0);
    if(!rc && (usb&USB_SUSPEND))rc=p->sink.event(p->sink.context,1);
    if(!rc && (usb&USB_RESUME))rc=p->sink.event(p->sink.context,2);
    if(!rc && p->connected)rc=ep0(p,(tx&1u)!=0);
    for(unsigned n=1;!rc && p->connected && n<AHV_USB_ENDPOINTS;++n) {
        rc=bulk_in(p,(uint8_t)(n|0x80u),(tx&(1u<<n))!=0);
        if(!rc)rc=bulk_out(p,(uint8_t)n);
    }
    p->polling=0;return rc?failure(p,rc):0;
}
int ahv_musb_pio_stop(AhvMusbPio *p)
{
    if(!p || !p->initialized || !p->ops.ready(p->ops.context))return AHV_USB_NOT_READY;
    int rc=connect(p,0);
    if(!rc)rc=w16(p,INTRTXE,0);
    if(!rc)rc=w16(p,INTRRXE,0);
    if(!rc)rc=w8(p,INTRUSBE,0);
    if(!rc && !p->error) {
        for(unsigned n=0;!rc && n<AHV_USB_QUEUES;++n)
            rc=flush(p,(uint8_t)((n%AHV_USB_ENDPOINTS)|(n>=AHV_USB_ENDPOINTS?0x80u:0)));
    }
    if(!rc && p->error)return p->error;
    if(!rc)p->initialized=0;
    return rc;
}
const AhvMusbPioReport *ahv_musb_pio_report(AhvMusbPio *p)
{
    if(!p)return 0;
    p->report.initialized=p->initialized;p->report.connected=p->connected;
    p->report.connection_uncertain=p->connection_uncertain;
    p->report.ep0_stage=p->ep0_stage;p->report.address=p->address;
    p->report.speed=p->speed;p->report.error=p->error;return &p->report;
}
