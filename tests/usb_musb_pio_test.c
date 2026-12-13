/* SPDX-License-Identifier: MIT */
/* Original register/packet fixture, not silicon or Apple execution. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "musb_pio.h"
#include "stock_status.h"
typedef struct {
    uint32_t length,actual;
    unsigned prepared,completed;
    int status,apply_address;
    uint8_t bytes[256];
} Request;
typedef struct {
    AhvMusbPio pio;
    AhvUsbController controller;
    uint8_t common[256],epbytes[6][32],fifo[6][64];
    uint16_t epwords[6][16],tx,rx;
    uint8_t usb,index;
    uint32_t fifo_length[6],fifo_read[6];
    unsigned mmio,reads,writes,fifo_reads,fifo_writes,acks,completions,events,cancels;
    unsigned incoming_setups,control_payload_bytes,reply_length,reply_zlp,cleared_control_halts;
    unsigned ep0_csr_writes,ep0_irq_clears,ep0_end_commands,ep0_stall_commands;
    unsigned rx_csr_writes,rx_rejected_commands;
    uint16_t last_rx_command;
    unsigned tx_csr_writes,tx_rejected_commands,tx_flush_commands,tx_underrun_clears;
    uint16_t last_tx_command;
    int lease,cable,fail_fifo,fail_flush,callback_flush,fail_power_write,fail_power_readback;
    int strict_rx_command,strict_tx_command;
    int control_presend_abort;
    uint8_t control_payload[256],last_control[8];
    Request replies[8];
    unsigned reply_at;
} Fixture;
static int ready(void *ctx){return ((Fixture *)ctx)->lease;}
static int cable(void *ctx){return ((Fixture *)ctx)->cable;}
static int read8(void *ctx,uint16_t reg,uint8_t *out)
{
    Fixture *f=ctx;assert(f->lease && reg<256 && reg!=0xc0);++f->mmio;++f->reads;
    if(reg==0x42)*out=f->index;
    else if(reg==0x4c)*out=f->usb;
    else if(reg>=0x80 && reg<0xa0)*out=f->epbytes[f->index][reg-0x80];
    else *out=f->common[reg];
    if(reg==0x40 && f->fail_power_readback)*out^=0x40;
    return 0;
}
static int read16(void *ctx,uint16_t reg,uint16_t *out)
{
    Fixture *f=ctx;assert(f->lease && !(reg&1u) && reg<256);++f->mmio;++f->reads;
    if(reg==0x44)*out=f->tx;
    else if(reg==0x46)*out=f->rx;
    else if(reg>=0x80 && reg<0xa0)*out=f->epwords[f->index][(reg-0x80)/2];
    else *out=(uint16_t)(f->common[reg]|((uint16_t)f->common[reg+1]<<8));
    return 0;
}
static int write8(void *ctx,uint16_t reg,uint8_t value)
{
    Fixture *f=ctx;assert(f->lease && reg<256 && reg!=0xc0);++f->mmio;++f->writes;
    if(reg==0x42) {assert(value<6);f->index=value;}
    else if(reg==0x4c)f->usb=(uint8_t)(f->usb&~value);
    else if(reg>=0x80 && reg<0xa0)f->epbytes[f->index][reg-0x80]=value;
    else f->common[reg]=value;
    if(reg==0x40 && f->fail_power_write)return AHV_USB_IO; /* Write may have applied. */
    return 0;
}
static int write16(void *ctx,uint16_t reg,uint16_t value)
{
    Fixture *f=ctx;assert(f->lease && !(reg&1u) && reg<256);
    /* Same bounded command admission as native_transport.c. A rejected
     * command must not reach the synthetic MMIO model. */
    if(reg==0x86 && f->strict_rx_command && (value&~0x11fdu)) {
        ++f->rx_rejected_commands;return AHV_USB_ARGUMENT;
    }
    if(reg==0x82 && f->index && f->strict_tx_command && (value&~0x20ffu)) {
        ++f->tx_rejected_commands;return AHV_USB_ARGUMENT;
    }
    ++f->mmio;++f->writes;
    if(reg==0x44) {if(value&1u)++f->ep0_irq_clears;f->tx=(uint16_t)(f->tx&~value);}
    else if(reg==0x46)f->rx=(uint16_t)(f->rx&~value);
    else if(reg>=0x80 && reg<0xa0) {
        uint16_t *csr=&f->epwords[f->index][(reg-0x80)/2];
        if(reg==0x82 && !f->index) {
            ++f->ep0_csr_writes;
            if(value&8u)++f->ep0_end_commands;
            if(value&0x20u)++f->ep0_stall_commands;
            uint16_t old=*csr;
            uint16_t status=(uint16_t)(old&(1u|4u|0x10u));
            if(value&0x40u) {status=(uint16_t)(status&~1u);f->epwords[0][4]=0;}
            if(value&0x80u)status=(uint16_t)(status&~0x10u);
            if(!(value&4u))status=(uint16_t)(status&~4u);
            *csr=(uint16_t)(status|(value&(2u|8u|0x20u)));
            if(value&0x100u) {
                if(f->fail_flush)*csr|=2;
                else {
                    /* Mentor CSR0H peripheral / TI PERI_CSR0: flush resets
                     * the shared FIFO and clears both packet-ready bits. */
                    *csr=(uint16_t)(*csr&~3u);f->epwords[0][4]=0;
                }
                f->fifo_length[0]=0;f->fifo_read[0]=0;
            }
        } else if(reg==0x82) {
            ++f->tx_csr_writes;f->last_tx_command=value;
            if(value&8u)++f->tx_flush_commands;
            if((*csr&4u) && !(value&4u) && !(value&8u))++f->tx_underrun_clears;
            uint16_t status=(uint16_t)(*csr&value&0xa6u);
            *csr=(uint16_t)(status|(value&(0x2000u|1u|0x10u)));
            if(value&8u) {
                if(f->fail_flush)*csr|=3;
                else *csr=(uint16_t)(*csr&~3u);
                f->fifo_length[f->index]=0;f->fifo_read[f->index]=0;
            }
        } else if(reg==0x86) {
            ++f->rx_csr_writes;f->last_rx_command=value;
            /* FIFOFull is read-only and describes packet capacity. Reading
             * the bytes does not free the single-packet slot until service. */
            uint16_t status=(uint16_t)((*csr&value&0x45u)|(*csr&2u));
            if(!(value&1u))status=(uint16_t)(status&~2u);
            *csr=(uint16_t)(status|(value&(0x1000u|0x20u)));
            if(value&0x10u) {
                if(f->fail_flush)*csr|=1;
                else *csr=(uint16_t)(*csr&~3u);
                f->fifo_length[f->index]=0;f->fifo_read[f->index]=0;
            }
        } else *csr=value;
    } else {f->common[reg]=(uint8_t)value;f->common[reg+1]=(uint8_t)(value>>8);}
    return 0;
}
static uint32_t read_fifo(void *ctx,uint16_t offset,void *buffer,uint32_t n)
{
    Fixture *f=ctx;assert(f->lease && !(offset&3u) && offset/4<6 && n<=64);
    unsigned ep=offset/4;++f->fifo_reads;
    if(f->fail_fifo)return n?n-1:0;
    assert(f->fifo_read[ep]+n<=f->fifo_length[ep]);
    memcpy(buffer,f->fifo[ep]+f->fifo_read[ep],n);f->fifo_read[ep]+=n;return n;
}
static uint32_t write_fifo(void *ctx,uint16_t offset,const void *buffer,uint32_t n)
{
    Fixture *f=ctx;assert(f->lease && !(offset&3u) && offset/4<6 && n<=64);
    unsigned ep=offset/4;++f->fifo_writes;
    if(f->fail_fifo)return n?n-1:0;
    memcpy(f->fifo[ep],buffer,n);f->fifo_length[ep]=n;f->fifo_read[ep]=0;return n;
}
static uint32_t length(void *ctx,void *request)
{(void)ctx;return ((Request *)request)->length;}
static int prepare(void *ctx,void *request)
{(void)ctx;Request *r=request;++r->prepared;assert(r->prepared==1);return 0;}
static uint32_t memory_read(void *ctx,void *request,uint32_t at,void *buffer,uint32_t n)
{(void)ctx;memcpy(buffer,((Request *)request)->bytes+at,n);return n;}
static uint32_t memory_write(void *ctx,void *request,uint32_t at,const void *buffer,uint32_t n)
{(void)ctx;memcpy(((Request *)request)->bytes+at,buffer,n);return n;}
static void complete(void *ctx,void *request,int status,uint32_t actual)
{
    Fixture *f=ctx;Request *r=request;assert(r->prepared==1 && !r->completed);
    ++r->completed;++f->completions;r->status=status;r->actual=actual;
    if(status==AHV_USB_CANCELLED)
        assert(ahv_usb_stock_status(status)==0xe0004050u);
    if(!status && r->apply_address)assert(!ahv_usb_controller_apply_address(&f->controller,
        f->pio.pending_address));
    if(f->callback_flush) {
        f->callback_flush=0;
        assert(!ahv_usb_controller_abort(&f->controller,0x83,AHV_USB_CANCELLED));
    }
}
static int next_in(void *ctx,uint8_t ep,void *buffer,uint32_t cap,uint32_t *actual)
{Fixture *f=ctx;return ahv_usb_next_in(&f->controller.transfers,ep,buffer,cap,actual);}
static int ack_in(void *ctx,uint8_t ep)
{Fixture *f=ctx;++f->acks;return ahv_usb_in_acked(&f->controller.transfers,ep);}
static int out(void *ctx,uint8_t ep,const void *buffer,uint32_t n)
{Fixture *f=ctx;return ahv_usb_receive_out(&f->controller.transfers,ep,buffer,n);}
static void reply(Fixture *f,unsigned n,int apply)
{
    assert(f->reply_at<8 && n<=256);Request *r=&f->replies[f->reply_at++];
    *r=(Request){.length=n,.apply_address=apply};
    for(unsigned i=0;i<n;++i)r->bytes[i]=(uint8_t)i;
    assert(!ahv_usb_controller_submit(&f->controller,0x80,r,n,0,0));
}
static int control(void *ctx,const void *buffer,int setup,uint32_t n)
{
    Fixture *f=ctx;const uint8_t *bytes=buffer;
    if(setup) {
        assert(n==8);++f->incoming_setups;memcpy(f->last_control,bytes,8);
        assert(!f->controller.transfers.endpoints[0].stalled);
        assert(!f->controller.transfers.endpoints[AHV_USB_ENDPOINTS].stalled);
        if(!ahv_usb_controller_setup_allowed(buffer,n)) {
            assert(!ahv_usb_controller_stall(&f->controller,0,1));
            assert(!ahv_usb_controller_stall(&f->controller,0x80,1));
            return AHV_USB_UNSUPPORTED;
        }
        if(bytes[1]==5) {
            assert(!ahv_usb_controller_stage_address(&f->controller,bytes[2]));reply(f,0,1);
        } else if(bytes[0]&0x80u) {
            /* Stock GET_DESCRIPTOR aborts EP80 immediately before submitting
             * the current SETUP's response. This cancels old queue ownership,
             * but must retain the newly admitted protocol state and RX hold. */
            if(f->control_presend_abort) {
                unsigned generation=f->pio.control_generation;
                unsigned csr_writes=f->ep0_csr_writes,irq_clears=f->ep0_irq_clears;
                assert(f->pio.ep0_stage==AHV_MUSB_EP0_IN && f->pio.ep0_hold_rx);
                assert(!ahv_usb_controller_abort(&f->controller,0x80,AHV_USB_CANCELLED));
                assert(f->pio.control_generation==generation);
                assert(f->pio.ep0_stage==AHV_MUSB_EP0_IN && f->pio.ep0_hold_rx);
                assert(f->epwords[0][1]&1);
                assert(f->fifo_read[0]==8 && f->fifo_length[0]==8);
                assert(f->ep0_csr_writes==csr_writes && f->ep0_irq_clears==irq_clears);
            }
            reply(f,f->reply_length,0);if(f->reply_zlp)reply(f,0,0);
        } else if(!bytes[6] && !bytes[7])reply(f,0,0);
    } else {
        assert(f->control_payload_bytes+n<=sizeof(f->control_payload));
        memcpy(f->control_payload+f->control_payload_bytes,buffer,n);f->control_payload_bytes+=n;
        unsigned requested=f->last_control[6]|((unsigned)f->last_control[7]<<8);
        if(n<64 || f->control_payload_bytes==requested)reply(f,0,0);
    }
    return 0;
}
static int event(void *ctx,unsigned which)
{
    Fixture *f=ctx;++f->events;
    if(which==0) {
        assert(!ahv_usb_controller_abort(&f->controller,0x80,AHV_USB_CANCELLED));
        assert(!ahv_usb_controller_abort(&f->controller,0,AHV_USB_CANCELLED));
        assert(!ahv_usb_controller_stage_address(&f->controller,0));
        assert(!ahv_usb_controller_apply_address(&f->controller,0));
    }
    return 0;
}
static int cable_event(void *ctx,int present)
{Fixture *f=ctx;assert(!present);(void)ahv_usb_controller_connect(&f->controller,0);return 0;}
static int cancel(void *ctx,uint8_t ep)
{Fixture *f=ctx;++f->cancels;return ahv_usb_controller_abort(&f->controller,ep,AHV_USB_CANCELLED);}
static int clear_control_halt(void *ctx)
{
    Fixture *f=ctx;++f->cleared_control_halts;
    assert(f->pio.preserve_setup && (f->epwords[0][1]&1));
    int rc=ahv_usb_controller_stall(&f->controller,0,0);
    if(!rc)rc=ahv_usb_controller_stall(&f->controller,0x80,0);
    assert(f->epwords[0][1]&1); /* Clearing halt must retain the saved SETUP. */
    return rc;
}
static void initialize(Fixture *f)
{
    memset(f,0,sizeof(*f));f->lease=f->cable=1;f->common[0x41]=0x80;f->common[0x40]=0x20;
    f->index=5;
    AhvMusbPioOps ops={f,ready,cable,read8,read16,write8,write16,read_fifo,write_fifo};
    AhvMusbPioSink sink={f,next_in,ack_in,out,control,event,cable_event,cancel,clear_control_halt};
    assert(!ahv_musb_pio_init(&f->pio,&ops,&sink));
    AhvUsbMemory memory={f,length,prepare,memory_read,memory_write,complete};
    AhvUsbTransport transport=ahv_musb_pio_transport(&f->pio);
    assert(!ahv_usb_controller_init(&f->controller,&memory,&transport));
    assert(!ahv_musb_pio_prepare(&f->pio) && f->index==5);
    assert(!(f->common[0x40]&0x60) && f->common[0x43]==0 && f->epbytes[0][0x18]==0);
    AhvUsbPipePlan plan[5]={{0,2,0,64},{1,2,0,64},{1,3,64,64},{0,2,0,64},{1,2,0,64}};
    uint8_t ids[5];assert(!ahv_usb_controller_plan(&f->controller,plan,5,ids,5));
    assert(ahv_usb_controller_descriptors(&f->controller,1)==AHV_USB_NOT_READY);
    assert(!ahv_usb_controller_connect(&f->controller,1));
    assert(f->common[0x40]==0x40 && f->index==5);
}
static void poll(Fixture *f)
{assert(!ahv_musb_pio_poll(&f->pio));assert(f->index==5);}
static void incoming(Fixture *f,unsigned ep,const uint8_t *bytes,unsigned n,int setup_end)
{
    assert(ep<6 && n<=64);if(n)memcpy(f->fifo[ep],bytes,n);
    f->fifo_length[ep]=n;f->fifo_read[ep]=0;f->epwords[ep][4]=(uint16_t)n;
    if(ep) {f->epwords[ep][3]|=1;f->rx|=(uint16_t)(1u<<ep);}
    else {f->epwords[0][1]|=(uint16_t)(1|(setup_end?0x10:0));f->tx|=1;}
}
static void ack(Fixture *f,unsigned ep)
{
    if(ep)f->epwords[ep][1]=(uint16_t)(f->epwords[ep][1]&~3u);
    else f->epwords[0][1]=(uint16_t)(f->epwords[0][1]&~(2u|8u));
    f->tx|=(uint16_t)(1u<<ep);
}
static void ep0_address_and_short_reply(void)
{
    Fixture f;initialize(&f);
    uint8_t setup[8]={0,5,42,0,0,0,0,0};incoming(&f,0,setup,8,0);poll(&f);
    assert(f.incoming_setups==1 && f.reply_at==1 && !f.replies[0].completed);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_IN && !(f.epwords[0][1]&2));
    assert(f.epbytes[0][0x18]==0 && f.pio.pending_address==42);
    poll(&f);assert(!f.replies[0].completed && !f.acks);
    ack(&f,0);poll(&f);
    assert(f.replies[0].completed==1 && !f.replies[0].actual && f.acks==1);
    assert(f.epbytes[0][0x18]==42 && f.pio.address==42);

    f.reply_length=64;f.reply_zlp=1;
    uint8_t get[8]={0x80,6,0,1,0,0,100,0};incoming(&f,0,get,8,0);poll(&f);
    assert(f.reply_at==3 && (f.epwords[0][1]&2) && !(f.epwords[0][1]&8));
    assert(!f.replies[1].completed && f.fifo_length[0]==64);
    ack(&f,0);poll(&f);
    assert(f.replies[1].completed==1 && f.replies[1].actual==64);
    assert(!f.replies[2].completed && (f.epwords[0][1]&(2u|8u))==(2u|8u));
    ack(&f,0);poll(&f);assert(f.replies[2].completed==1 && !f.replies[2].actual);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_OUT);
    incoming(&f,0,0,0,0);poll(&f);assert(f.pio.ep0_stage==AHV_MUSB_EP0_IDLE);

    get[3]=6;incoming(&f,0,get,8,0);poll(&f);
    assert(f.epwords[0][1]&0x20 && f.reply_at==3);
    assert(f.controller.transfers.endpoints[0].stalled && f.controller.transfers.endpoints[6].stalled);
    unsigned clears=f.cleared_control_halts;
    get[3]=1;f.reply_length=18;f.reply_zlp=0;incoming(&f,0,get,8,0);poll(&f);
    assert(f.reply_at==4 && (f.epwords[0][1]&2) && !(f.epwords[0][1]&0x20));
    assert(!f.controller.transfers.endpoints[0].stalled && !f.controller.transfers.endpoints[6].stalled);
    assert(f.cleared_control_halts==clears+1);
}
static void status_irq_requires_completed_dataend(void)
{
    Fixture f;initialize(&f);
    uint8_t setup[8]={0,5,42,0,0,0,0,0};incoming(&f,0,setup,8,0);poll(&f);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_IN && (f.epwords[0][1]&8));
    /* Clearing a halt outside saved-new-SETUP admission cannot clear the
     * legitimate status DATAEND or authorize its deferred address early. */
    assert(!ahv_usb_controller_stall(&f.controller,0,0));
    assert(!ahv_usb_controller_stall(&f.controller,0x80,0));
    assert((f.epwords[0][1]&8) && f.pio.endpoints[6].pending);
    assert(!f.replies[0].completed && !f.acks && !f.pio.address);
    assert(!(f.epwords[0][1]&2) && f.pio.pending_address==42);
    /* A real endpoint latch alone is insufficient while the status command
     * still reports DATAEND. Preserve ownership and the old address. */
    f.tx|=1;poll(&f);
    assert(!f.replies[0].completed && !f.acks && !f.pio.address);
    assert(f.pio.endpoints[AHV_USB_ENDPOINTS].pending && (f.epwords[0][1]&8));
    /* Clearing DATAEND without an endpoint interrupt also proves no ACK. */
    f.epwords[0][1]=(uint16_t)(f.epwords[0][1]&~8u);poll(&f);
    assert(!f.replies[0].completed && !f.acks && !f.pio.address);
    ack(&f,0);poll(&f);
    assert(f.replies[0].completed==1 && !f.replies[0].actual && f.acks==1);
    assert(f.pio.address==42 && f.epbytes[0][0x18]==42);
}
static void qualifier_stall_then_configuration_presend_abort(void)
{
    for(unsigned stale_end=0;stale_end<2;++stale_end) {
        Fixture f;initialize(&f);
        uint8_t qualifier[8]={0x80,6,0,6,0,0,10,0};
        incoming(&f,0,qualifier,8,0);poll(&f);
        assert(!f.pio.error && !f.controller.error && !f.reply_at && !f.fifo_writes);
        assert(f.ep0_stall_commands && !f.ep0_end_commands);
        assert((f.epwords[0][1]&0x28u)==0x20u);
        assert(f.controller.transfers.endpoints[0].stalled &&
               f.controller.transfers.endpoints[6].stalled);
        /* Model the completed STALL/new-SETUP boundary. The second case
         * supplies the exact inherited DATAEND observed on the phone; this
         * is synthetic register state, not a generated success or ACK. */
        f.epwords[0][1]=(uint16_t)(stale_end?8u:0u);
        f.reply_length=9;f.control_presend_abort=1;
        uint8_t config[8]={0x80,6,0,2,0,0,9,0};
        incoming(&f,0,config,8,0);
        assert(f.epwords[0][1]==(stale_end?9u:1u));
        poll(&f);
        assert(f.incoming_setups==2 && f.cleared_control_halts==2);
        assert(!f.pio.error && !f.controller.error && f.reply_at==1);
        assert(f.fifo_writes==1 && f.fifo_length[0]==9);
        assert(!f.controller.transfers.endpoints[0].stalled &&
               !f.controller.transfers.endpoints[6].stalled);
        /* Only the newly queued final IN data packet issues DATAEND. The
         * two halt-clear commands did not reuse the obsolete status bit. */
        assert(f.ep0_end_commands==1 && (f.epwords[0][1]&0x0au)==0x0au);
        assert(!f.replies[0].completed && !f.acks);
        poll(&f);assert(!f.replies[0].completed && !f.acks);
        ack(&f,0);poll(&f);
        assert(f.replies[0].completed==1 && f.replies[0].actual==9 &&
               !f.replies[0].status && f.acks==1);
        assert(f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_OUT);
        incoming(&f,0,0,0,0);poll(&f);
        assert(f.pio.ep0_stage==AHV_MUSB_EP0_IDLE);

        /* A later standalone abort remains real cancellation. */
        incoming(&f,0,config,8,0);poll(&f);
        assert(f.reply_at==2 && !f.replies[1].completed);
        assert(!ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED));
        assert(f.replies[1].completed==1 && f.replies[1].status==AHV_USB_CANCELLED &&
               !f.replies[1].actual && f.acks==1);
        f.usb=4;poll(&f);assert(f.events==1 && !f.pio.address && f.pio.speed==1);
        assert(!ahv_usb_controller_stop(&f.controller,AHV_USB_CANCELLED));
        assert(!ahv_musb_pio_stop(&f.pio) && !f.pio.initialized && !f.pio.connected);
    }
}
static void setupend_cancellation_reset_and_control_out(void)
{
    Fixture f;initialize(&f);f.reply_length=18;
    uint8_t get[8]={0x80,6,0,1,0,0,18,0};incoming(&f,0,get,8,0);poll(&f);
    assert(!f.replies[0].completed);
    uint8_t set[8]={0,5,7,0,0,0,0,0};incoming(&f,0,set,8,1);poll(&f);
    assert(f.replies[0].completed==1 && f.replies[0].status==AHV_USB_CANCELLED && !f.replies[0].actual);
    assert(f.incoming_setups==2 && !memcmp(f.last_control,set,8) && f.reply_at==2);
    assert(f.epbytes[0][0x18]==0 && !f.replies[1].completed);
    ack(&f,0);poll(&f);assert(f.epbytes[0][0x18]==7);
    f.usb=4;poll(&f);assert(f.events==1 && f.pio.speed==1 && !f.epbytes[0][0x18]);
    assert(!f.tx && !f.rx && !f.usb);

    uint8_t out_setup[8]={0x21,1,0,0,0,0,70,0};incoming(&f,0,out_setup,8,0);poll(&f);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_OUT && !(f.epwords[0][1]&1));
    uint8_t payload[64];for(unsigned i=0;i<64;++i)payload[i]=(uint8_t)(i+1);
    incoming(&f,0,payload,64,0);poll(&f);
    assert(f.control_payload_bytes==64 && !(f.epwords[0][1]&1));
    incoming(&f,0,payload,6,0);poll(&f);
    assert(f.control_payload_bytes==70 && f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_IN);
    assert(!f.replies[2].completed && !(f.epwords[0][1]&2));
    poll(&f);assert(!f.replies[2].completed);
    ack(&f,0);poll(&f);assert(f.replies[2].completed==1 && !f.replies[2].actual);
}
static void stock_presend_abort_and_later_real_cancellation(void)
{
    Fixture f;initialize(&f);f.reply_length=18;f.control_presend_abort=1;
    uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_IN && !f.pio.ep0_hold_rx);
    assert(f.fifo_length[0]==18 && (f.epwords[0][1]&(2u|8u))==(2u|8u));
    assert(!f.replies[0].completed && !f.acks);
    poll(&f);assert(!f.replies[0].completed && !f.acks);
    ack(&f,0);poll(&f);
    assert(f.replies[0].completed==1 && f.replies[0].actual==18 && !f.replies[0].status);
    incoming(&f,0,0,0,0);poll(&f);assert(f.pio.ep0_stage==AHV_MUSB_EP0_IDLE);

    incoming(&f,0,get,8,0);poll(&f);assert(!f.replies[1].completed);
    uint8_t set[8]={0,5,9,0,0,0,0,0};incoming(&f,0,set,8,1);poll(&f);
    assert(f.replies[1].completed==1 && f.replies[1].status==AHV_USB_CANCELLED);
    assert(!f.replies[2].completed && f.pio.ep0_stage==AHV_MUSB_EP0_STATUS_IN);
    ack(&f,0);poll(&f);assert(f.epbytes[0][0x18]==9 && f.replies[2].completed==1);

    incoming(&f,0,get,8,0);poll(&f);assert(!f.replies[3].completed);
    unsigned generation=f.pio.control_generation;
    assert(!ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED));
    assert(f.pio.control_generation!=generation && f.pio.ep0_stage==AHV_MUSB_EP0_IDLE);
    assert(!f.pio.ep0_hold_rx && f.replies[3].completed==1 && !(f.epwords[0][1]&2));
}
static void admitted_setup_abort_retains_hardware_and_cancels_old_queue(void)
{
    Fixture f;initialize(&f);reply(&f,18,0);
    uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);
    /* Reproduce the observed stock sender's entry after SETUP was copied
     * and admitted, before the new response has been placed in hardware. */
    f.fifo_read[0]=8;memcpy(f.pio.setup,get,8);
    f.pio.dispatching_setup=1;f.pio.ep0_hold_rx=1;
    f.pio.ep0_stage=AHV_MUSB_EP0_IN;f.pio.control_length=64;
    unsigned generation=f.pio.control_generation;
    unsigned writes=f.ep0_csr_writes,clears=f.ep0_irq_clears;
    assert(!ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED));
    assert(f.replies[0].completed==1 && f.replies[0].status==AHV_USB_CANCELLED);
    assert(!f.replies[0].actual && !f.acks);
    assert(f.epwords[0][1]&1u); /* Primary-derived flush semantics reject old source here. */
    assert(f.fifo_length[0]==8 && f.fifo_read[0]==8);
    assert(f.ep0_csr_writes==writes && f.ep0_irq_clears==clears && (f.tx&1u));
    assert(f.pio.control_generation==generation && f.pio.ep0_hold_rx && f.index==5);
    assert(f.pio.ep0_stage==AHV_MUSB_EP0_IN);
}
static void inconsistent_setup_abort_retains_work_and_fails_closed(void)
{
    static const uint16_t csrs[]={0,3,0x11,1,1,1,9,0x21,5,1,1};
    for(unsigned n=0;n<sizeof(csrs)/sizeof(csrs[0]);++n) {
        Fixture f;initialize(&f);reply(&f,18,0);
        f.epwords[0][1]=csrs[n];f.pio.dispatching_setup=1;
        f.pio.ep0_stage=n==3?AHV_MUSB_EP0_IDLE:AHV_MUSB_EP0_IN;
        f.pio.ep0_hold_rx=(uint8_t)(n!=4);
        f.pio.endpoints[AHV_USB_ENDPOINTS].pending=(uint8_t)(n==5);
        f.pio.endpoints[0].halted=(uint8_t)(n==9);
        f.pio.endpoints[AHV_USB_ENDPOINTS].halted=(uint8_t)(n==10);
        unsigned generation=f.pio.control_generation;
        unsigned writes=f.ep0_csr_writes,clears=f.ep0_irq_clears;
        assert(ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED)==AHV_USB_IO);
        assert(f.pio.error==AHV_USB_IO && !f.replies[0].completed);
        assert(f.ep0_csr_writes==writes && f.ep0_irq_clears==clears && f.index==5);
        assert(f.pio.control_generation==generation && f.epwords[0][1]==csrs[n]);
    }
}
static void reset_cannot_ack_coalesced_old_ep0_tx(void)
{
    Fixture f;initialize(&f);f.reply_length=18;f.control_presend_abort=1;
    uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
    assert(!f.replies[0].completed);
    ack(&f,0);f.usb=4;poll(&f);
    assert(f.replies[0].completed==1 && f.replies[0].status==AHV_USB_CANCELLED);
    assert(!f.replies[0].actual && !f.acks && f.pio.ep0_stage==AHV_MUSB_EP0_IDLE);
    poll(&f);assert(f.replies[0].completed==1 && !f.acks);
}
static void bulk_real_ack_held_out_and_reentrancy(void)
{
    Fixture f;initialize(&f);
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    assert(!ahv_usb_controller_activate(&f.controller,2,2,64,0));
    assert(f.epwords[3][0]==64 && f.epbytes[3][0x10]==3 && f.epwords[3][9]==264);
    assert(f.epwords[2][2]==64 && f.epbytes[2][0x14]==3 && f.epwords[2][11]==200);
    assert(f.epbytes[3][0x0c]==0 && f.epbytes[3][0x0d]==0);
    Request in={.length=128};for(unsigned i=0;i<128;++i)in.bytes[i]=(uint8_t)i;
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&in,128,0,0));poll(&f);
    assert(f.fifo_length[3]==64 && !in.completed && !in.actual);
    f.epwords[3][1]=(uint16_t)(f.epwords[3][1]&~3u);poll(&f);
    assert(!in.completed && !f.acks); /* Empty FIFO without IRQ is not ACK. */
    ack(&f,3);poll(&f);assert(!in.completed && f.fifo_length[3]==64 && f.acks==1);
    ack(&f,3);poll(&f);assert(in.completed==1 && in.actual==128 && f.acks==2);
    unsigned writes=f.fifo_writes;poll(&f);assert(f.fifo_writes==writes); /* No invented ZLP. */
    Request zero={0};assert(!ahv_usb_controller_submit(&f.controller,0x83,&zero,0,0,0));poll(&f);
    assert(!zero.completed && (f.epwords[3][1]&1));ack(&f,3);poll(&f);
    assert(zero.completed==1 && !zero.actual);

    uint8_t packet[64];memset(packet,0x55,sizeof(packet));incoming(&f,2,packet,64,0);poll(&f);
    assert(f.pio.endpoints[2].rx_held && (f.epwords[2][3]&1));unsigned reads=f.fifo_reads;
    poll(&f);assert(f.fifo_reads==reads);
    Request receive={.length=128};
    assert(!ahv_usb_controller_submit(&f.controller,2,&receive,128,0,0));poll(&f);
    assert(!receive.completed && !(f.epwords[2][3]&1) && f.fifo_reads==reads);
    incoming(&f,2,packet,5,0);poll(&f);
    assert(receive.completed==1 && receive.actual==69 && !receive.status);
    for(unsigned i=0;i<69;++i)assert(receive.bytes[i]==0x55);

    Request old={.length=1},next={.length=1};
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&old,1,0,0));
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&next,1,0,0));poll(&f);
    f.callback_flush=1;ack(&f,3);poll(&f);
    assert(old.completed==1 && old.actual==1 && !old.status);
    assert(next.completed==1 && next.status==AHV_USB_CANCELLED && !next.actual);
    assert(!f.pio.endpoints[9].pending);
}
static void initialize_bulk_underrun(Fixture *f,const AhvMusbPioOps *backend)
{
    initialize(f);if(backend)f->pio.ops=*backend;
    f->strict_tx_command=1;
    assert(!ahv_usb_controller_configuration(&f->controller,1));
    assert(!ahv_usb_controller_activate(&f->controller,0x83,2,64,0));
}
static Fixture *underrun_target;
static int (*underrun_write)(void *,uint16_t,uint16_t);
static unsigned underrun_write_failure;
static int failed_underrun_clear(void *context,uint16_t reg,uint16_t value)
{
    int clear=reg==0x82 && underrun_target->index==3 &&
        (underrun_target->epwords[3][1]&4u) && !(value&4u) && !(value&8u);
    if(clear && underrun_write_failure==1)return AHV_USB_IO;
    int rc=underrun_write(context,reg,value);
    return clear && underrun_write_failure==2?AHV_USB_IO:rc;
}
static void bulk_underrun_preserves_publication(Fixture *f,const AhvMusbPioOps *backend)
{
    /* Empty endpoint + real IN/NAK status is recoverable, never a request ACK. */
    initialize_bulk_underrun(f,backend);f->epwords[3][1]=0x2004;f->tx=8;
    unsigned flush=f->tx_flush_commands,writes=f->fifo_writes,reads=f->fifo_reads;
    poll(f);
    assert(f->epwords[3][1]==0x2000 && f->last_tx_command==0x20a2 &&
           f->tx_underrun_clears==1 && f->tx_flush_commands==flush &&
           !f->acks && !f->pio.report.in_acks && !f->pio.endpoints[9].pending &&
           f->fifo_writes==writes && f->fifo_reads==reads && !f->tx_rejected_commands);

    /* Already published packet with ready/FIFO occupancy stays byte-owned;
     * an underrun latch while READY is set is not completion evidence. */
    initialize_bulk_underrun(f,backend);Request ready_packet={.length=20};
    for(unsigned i=0;i<20;++i)ready_packet.bytes[i]=(uint8_t)(0x90+i);
    assert(!ahv_usb_controller_submit(&f->controller,0x83,&ready_packet,20,0,0));poll(f);
    f->epwords[3][1]=0x2007;f->tx=8;
    uint8_t retained[20];memcpy(retained,f->fifo[3],20);
    writes=f->fifo_writes;flush=f->tx_flush_commands;
    uint32_t generation=f->pio.endpoints[9].generation;poll(f);
    assert(f->epwords[3][1]==0x2003 && f->last_tx_command==0x20a3 &&
           f->pio.endpoints[9].pending && !f->pio.endpoints[9].retry &&
           f->pio.endpoints[9].generation==generation && !ready_packet.completed &&
           !ready_packet.actual && !f->acks && f->fifo_writes==writes &&
           f->tx_flush_commands==flush && !memcmp(retained,f->fifo[3],20));
    ack(f,3);poll(f);poll(f);
    assert(ready_packet.completed==1 && ready_packet.actual==20 && !ready_packet.status && f->acks==1);

    /* READY clear plus another endpoint's IRQ is still not ACK. Ownership,
     * bytes and generation survive until a real post-publication EP3 IRQ. */
    initialize_bulk_underrun(f,backend);Request pending={.length=20};
    assert(!ahv_usb_controller_submit(&f->controller,0x83,&pending,20,0,0));poll(f);
    writes=f->fifo_writes;flush=f->tx_flush_commands;generation=f->pio.endpoints[9].generation;
    f->epwords[3][1]=0x2004;f->tx=1;poll(f);
    assert(!pending.completed && !pending.actual && !f->acks && f->pio.endpoints[9].pending &&
           !f->pio.endpoints[9].retry && f->pio.endpoints[9].packet_bytes==20 &&
           f->pio.endpoints[9].generation==generation && f->fifo_writes==writes && f->tx_flush_commands==flush);
    ack(f,3);poll(f);poll(f);
    assert(pending.completed==1 && pending.actual==20 && !pending.status && f->acks==1);

    /* Real owned-packet ACK followed by an empty IN may coalesce with04.
     * Preserve the complete original ACK gate; do not blanket-drop the IRQ. */
    initialize_bulk_underrun(f,backend);Request coalesced={.length=20};
    assert(!ahv_usb_controller_submit(&f->controller,0x83,&coalesced,20,0,0));poll(f);
    writes=f->fifo_writes;flush=f->tx_flush_commands;ack(f,3);f->epwords[3][1]|=4;poll(f);poll(f);
    assert(coalesced.completed==1 && coalesced.actual==20 && !coalesced.status && f->acks==1 &&
           f->fifo_writes==writes && f->tx_flush_commands==flush && !f->pio.endpoints[9].pending);

    /* Stall ownership and existing SENTSTALL retry behavior stay intact. */
    initialize_bulk_underrun(f,backend);Request stalled={.length=20};
    assert(!ahv_usb_controller_submit(&f->controller,0x83,&stalled,20,0,0));poll(f);
    assert(!ahv_usb_controller_stall(&f->controller,0x83,1));
    f->epwords[3][1]=0x2034;f->tx=8;flush=f->tx_flush_commands;writes=f->fifo_writes;poll(f);
    assert(f->pio.endpoints[9].halted && f->pio.endpoints[9].retry && f->pio.endpoints[9].pending &&
           f->epwords[3][1]==0x2010 && !stalled.completed && !stalled.actual && !f->acks &&
           f->tx_flush_commands==flush && f->fifo_writes==writes);
    assert(!ahv_usb_controller_abort(&f->controller,0x83,AHV_USB_CANCELLED));
    assert(stalled.completed==1 && stalled.status==AHV_USB_CANCELLED && !stalled.actual &&
           !f->pio.endpoints[9].pending && !f->acks);

    /* INCOMPLETE is still rejected, including combined INCOMPLETE+UNDERRUN. */
    for(unsigned bits=0x80;bits<=0x84;bits+=4) {
        initialize_bulk_underrun(f,backend);f->epwords[3][1]=(uint16_t)(0x2000|bits);
        unsigned clears=f->tx_underrun_clears,csr_writes=f->tx_csr_writes;
        assert(ahv_musb_pio_poll(&f->pio)==AHV_USB_IO && f->pio.error==AHV_USB_IO && f->index==5);
        assert(f->epwords[3][1]==(0x2000|bits) && f->tx_underrun_clears==clears &&
               f->tx_csr_writes==csr_writes && !f->acks);
    }
    /* Both rejected-before-write and applied-but-failed writes fail closed;
     * their actual operation error never turns into packet completion. */
    for(unsigned mode=1;mode<=2;++mode) {
        initialize_bulk_underrun(f,backend);Request owned={.length=20};
        assert(!ahv_usb_controller_submit(&f->controller,0x83,&owned,20,0,0));poll(f);
        ack(f,3);f->epwords[3][1]|=4;writes=f->fifo_writes;flush=f->tx_flush_commands;
        underrun_target=f;underrun_write=f->pio.ops.write16;underrun_write_failure=mode;
        f->pio.ops.write16=failed_underrun_clear;
        assert(ahv_musb_pio_poll(&f->pio)==AHV_USB_IO && f->pio.error==AHV_USB_IO && f->index==5);
        assert(!owned.completed && !owned.actual && !f->acks && f->pio.endpoints[9].pending &&
               f->fifo_writes==writes && f->tx_flush_commands==flush);
        assert(!!(f->epwords[3][1]&4u)==(mode==1));
    }
    /* Keep actual backend's DMA/auto/reserved-bit command admission strict. */
    initialize_bulk_underrun(f,backend);f->epwords[3][1]=0x2104;
    assert(ahv_musb_pio_poll(&f->pio)==AHV_USB_ARGUMENT && f->pio.error==AHV_USB_ARGUMENT && f->index==5);
    assert(f->epwords[3][1]==0x2104 && !f->tx_underrun_clears && !f->acks);
}
static void initialize_bulk_full(Fixture *f,const AhvMusbPioOps *backend)
{
    initialize(f);
    if(backend)f->pio.ops=*backend;
    f->strict_rx_command=1;
    assert(!ahv_usb_controller_configuration(&f->controller,1));
    assert(!ahv_usb_controller_activate(&f->controller,2,2,64,0));
    /* Reproduce the real backend rejection without weakening its mask. */
    unsigned writes=f->mmio;
    assert(f->pio.ops.write16(f->pio.ops.context,0x86,0x46)==AHV_USB_ARGUMENT);
    assert(f->mmio==writes);
}
static void bulk_full_short_packet(Fixture *f,const AhvMusbPioOps *backend)
{
    initialize_bulk_full(f,backend);
    Request receive={.length=128};
    assert(!ahv_usb_controller_submit(&f->controller,2,&receive,128,0,0));
    uint8_t bytes[20];for(unsigned i=0;i<sizeof(bytes);++i)bytes[i]=(uint8_t)(0xb0+i);
    incoming(f,2,bytes,sizeof(bytes),0);f->epwords[2][3]|=2;
    assert(f->epwords[2][3]==3); /* FIFOFull is not a 64-byte count. */
    unsigned csr_writes=f->rx_csr_writes,reads=f->fifo_reads,rejects=f->rx_rejected_commands;
    poll(f);
    assert(receive.completed==1 && receive.actual==sizeof(bytes) && !receive.status);
    assert(!memcmp(receive.bytes,bytes,sizeof(bytes)) && !f->pio.endpoints[2].rx_held);
    assert(f->rx_csr_writes==csr_writes+1 && f->last_rx_command==0x44);
    assert(!(f->epwords[2][3]&3u) && !(f->rx&4u));
    assert(f->fifo_reads==reads+1 && f->rx_rejected_commands==rejects);
    assert(f->pio.report.out_packets==1 && f->pio.report.out_bytes==sizeof(bytes));
    assert(!f->acks && !f->pio.report.in_acks && !f->pio.error);
    poll(f);assert(receive.completed==1 && f->fifo_reads==reads+1);
    assert(f->pio.report.out_packets==1 && !f->acks);
}
static void bulk_full_backpressure_cancel(Fixture *f,const AhvMusbPioOps *backend)
{
    initialize_bulk_full(f,backend);
    uint8_t old[7]={1,2,3,4,5,6,7};
    incoming(f,2,old,sizeof(old),0);f->epwords[2][3]|=2;
    unsigned reads=f->fifo_reads,csr_writes=f->rx_csr_writes;
    poll(f);poll(f);
    assert(f->fifo_reads==reads+1 && f->rx_csr_writes==csr_writes);
    assert(f->epwords[2][3]==3 && f->pio.endpoints[2].rx_held);
    assert(f->pio.endpoints[2].packet_bytes==sizeof(old));
    assert(!memcmp(f->pio.endpoints[2].packet,old,sizeof(old)));
    assert(!f->completions && !f->pio.report.out_packets && !f->acks);
    Request receive={.length=128};
    assert(!ahv_usb_controller_submit(&f->controller,2,&receive,128,0,0));poll(f);
    assert(receive.completed==1 && receive.actual==sizeof(old) && !receive.status);
    assert(!memcmp(receive.bytes,old,sizeof(old)) && f->fifo_reads==reads+1);
    assert(f->last_rx_command==0x44 && !(f->epwords[2][3]&3u));
    poll(f);assert(receive.completed==1 && f->pio.report.out_packets==1 && !f->acks);

    /* Cancel a request before the held packet is delivered. Its bytes must
     * not leak into the next request after the explicit hardware flush. */
    incoming(f,2,old,sizeof(old),0);f->epwords[2][3]|=2;poll(f);
    Request cancelled={.length=128};memset(cancelled.bytes,0xa5,sizeof(cancelled.bytes));
    assert(!ahv_usb_controller_submit(&f->controller,2,&cancelled,128,0,0));
    assert(!ahv_usb_controller_abort(&f->controller,2,AHV_USB_CANCELLED));
    assert(cancelled.completed==1 && cancelled.status==AHV_USB_CANCELLED && !cancelled.actual);
    for(unsigned i=0;i<sizeof(cancelled.bytes);++i)assert(cancelled.bytes[i]==0xa5);
    assert(!f->pio.endpoints[2].rx_held && !(f->epwords[2][3]&3u));
    assert(f->pio.report.out_packets==1 && !f->acks);

    Request partial={.length=128};uint8_t full[64];memset(full,0x62,sizeof(full));
    assert(!ahv_usb_controller_submit(&f->controller,2,&partial,128,0,0));
    incoming(f,2,full,sizeof(full),0);f->epwords[2][3]|=2;poll(f);
    assert(!partial.completed && !memcmp(partial.bytes,full,sizeof(full)));
    assert(!ahv_usb_controller_abort(&f->controller,2,AHV_USB_CANCELLED));
    assert(partial.completed==1 && partial.status==AHV_USB_CANCELLED && partial.actual==64);
    assert(!memcmp(partial.bytes,full,sizeof(full)));

    Request next={.length=128};uint8_t fresh[11];memset(fresh,0xe3,sizeof(fresh));
    assert(!ahv_usb_controller_submit(&f->controller,2,&next,128,0,0));
    incoming(f,2,fresh,sizeof(fresh),0);f->epwords[2][3]|=2;poll(f);
    assert(next.completed==1 && next.actual==sizeof(fresh) && !next.status);
    assert(!memcmp(next.bytes,fresh,sizeof(fresh)) && !f->pio.endpoints[2].rx_held);
    assert(!(f->epwords[2][3]&3u) && f->pio.report.out_packets==3);
    assert(!f->acks && !f->pio.report.in_acks && !f->pio.error);
}
static void finite_rejections_and_retained_failure(void)
{
    Fixture f;initialize(&f);AhvUsbTransport t=ahv_musb_pio_transport(&f.pio);
    assert(t.enable(t.context,0x86,2,64,0,64)==AHV_USB_UNSUPPORTED);
    assert(t.enable(t.context,0x81,1,64,0,64)==AHV_USB_UNSUPPORTED);
    assert(t.enable(t.context,0x81,2,512,0,64)==AHV_USB_UNSUPPORTED);
    assert(t.apply_address(t.context,42)==AHV_USB_NOT_READY);
    unsigned mmio=f.mmio;f.lease=0;
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_NOT_READY && f.mmio==mmio);
    assert(ahv_usb_controller_connect(&f.controller,0)==AHV_USB_NOT_READY);
    assert(f.mmio==mmio && f.controller.connected && f.pio.connected);
    assert(ahv_musb_pio_report(&f.pio)->connected==1 && f.pio.connection_uncertain);
    assert(t.connect(t.context,1)==AHV_USB_NOT_READY && f.mmio==mmio);
    f.lease=1;assert(!t.connect(t.context,0) && !f.pio.connected && !f.pio.connection_uncertain);
    f.fail_flush=1;
    assert(t.flush(t.context,0x80)==AHV_USB_IO);
    assert(f.pio.error==AHV_USB_IO && f.pio.initialized);
    assert(ahv_musb_pio_stop(&f.pio)==AHV_USB_IO && f.pio.initialized);
    assert(!(f.common[0x40]&0x40));

    initialize(&f);t=ahv_musb_pio_transport(&f.pio);f.fail_power_write=1;
    assert(t.connect(t.context,0)==AHV_USB_IO && f.pio.connected && f.pio.connection_uncertain);
    assert(!(f.common[0x40]&0x40)); /* Applied write is not a successful verified operation. */
    assert(ahv_musb_pio_stop(&f.pio)==AHV_USB_IO && f.pio.initialized);
    f.fail_power_write=0;assert(!t.connect(t.context,0) && !f.pio.connection_uncertain);
    initialize(&f);t=ahv_musb_pio_transport(&f.pio);f.fail_power_readback=1;
    assert(t.connect(t.context,0)==AHV_USB_IO && f.pio.connected && f.pio.connection_uncertain);
    assert(ahv_musb_pio_stop(&f.pio)==AHV_USB_IO && f.pio.initialized);

    initialize(&f);f.common[0x40]|=0x10;f.usb=4;
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_UNSUPPORTED && !f.events);
    initialize(&f);f.reply_length=18;f.fail_fifo=1;
    uint8_t get[8]={0x80,6,0,1,0,0,18,0};incoming(&f,0,get,8,0);
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO && !f.incoming_setups);
}
int main(void)
{
    assert(ahv_usb_stock_status(0)==0);
    assert(ahv_usb_stock_status(AHV_USB_ARGUMENT)==0xe00002c2u);
    assert(ahv_usb_stock_status(AHV_USB_UNSUPPORTED)==0xe00002c7u);
    assert(ahv_usb_stock_status(AHV_USB_NOT_READY)==0xe00002d8u);
    assert(ahv_usb_stock_status((int)0xe00002edu)==0xe00002edu);
    assert(ahv_usb_stock_status((int)0xe0004050u)==0xe0004050u);
    assert(ahv_usb_stock_status(AHV_USB_BUSY)==0xe00002bcu);
    assert(ahv_usb_stock_status(AHV_USB_IO)==0xe00002bcu);
    assert(ahv_usb_stock_status(AHV_USB_TIMEOUT)==0xe00002bcu);
    assert(ahv_usb_stock_status(AHV_USB_OVERFLOW)==0xe00002bcu);
    assert(ahv_usb_stock_status(-99)==0xe00002bcu);
    assert(ahv_usb_stock_status(1)==0xe00002bcu);
    admitted_setup_abort_retains_hardware_and_cancels_old_queue();
    inconsistent_setup_abort_retains_work_and_fails_closed();
    ep0_address_and_short_reply();status_irq_requires_completed_dataend();
    qualifier_stall_then_configuration_presend_abort();
    setupend_cancellation_reset_and_control_out();
    stock_presend_abort_and_later_real_cancellation();
    reset_cannot_ack_coalesced_old_ep0_tx();
    Fixture full;bulk_full_short_packet(&full,0);bulk_full_backpressure_cancel(&full,0);
    bulk_real_ack_held_out_and_reentrancy();finite_rejections_and_retained_failure();
    Fixture underrun;bulk_underrun_preserves_publication(&underrun,0);
    puts("SYNTHETIC_USB_MUSB_PIO_PASS");return 0;
}
