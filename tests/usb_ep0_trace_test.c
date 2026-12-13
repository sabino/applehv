/* SPDX-License-Identifier: MIT */
/* Original synthetic register/queue fixture. No silicon or Apple execution. */
#define main existing_pio_fixture_main
#include "usb_musb_pio_test.c"
#undef main
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
static uint64_t ticks;
uint64_t ahv_musb_ep0_trace_test_counter(void){return ++ticks;}
static const AhvMusbEp0TraceEvent *find(const AhvMusbEp0Trace *r,unsigned kind,
                                      unsigned reg,uint32_t value,int result)
{
    for(unsigned i=0;i<r->count;++i) {
        const AhvMusbEp0TraceEvent *e=&r->events[i];
        if(e->kind==kind && e->reg==reg && e->value==value && e->result==result)return e;
    }
    return 0;
}
typedef struct {
    unsigned operation,width,reg,value,index,generation;
} Access;
static Access accesses[2048];
static unsigned access_count,observer_boundary,observer_index_seen,observer_fault;
enum { A_READ=1,A_WRITE,A_FIFO,A_EVENT };
static void access_record(Fixture *f,unsigned operation,unsigned width,unsigned reg,unsigned value)
{
    assert(access_count<sizeof(accesses)/sizeof(accesses[0]));
    accesses[access_count++]=(Access){operation,width,reg,value,f->index,f->pio.control_generation};
}
static int audited_read8(void *context,uint16_t reg,uint8_t *out)
{
    Fixture *f=context;int rc=read8(context,reg,out);
    access_record(f,A_READ,8,reg,*out);
    if(reg==0x42 && observer_boundary) {
        observer_index_seen=1;
        if(observer_fault==1) {*out=0xee;return AHV_USB_IO;}
        if(observer_fault==2)*out=3; /* Wrong selection is evidence; no repair. */
    }
    return rc;
}
static int audited_read16(void *context,uint16_t reg,uint16_t *out)
{
    Fixture *f=context;int rc=read16(context,reg,out);
    access_record(f,A_READ,16,reg,*out);
    if(reg==0x82 && !f->index && observer_boundary && observer_index_seen) {
        if(observer_fault==3) {*out=0xbeef;return AHV_USB_IO;}
        if(observer_fault==4 && observer_boundary==AHV_EP0_TRACE_BOUNDARY_SERVICE_RX)*out=1;
    }
    return rc;
}
static int audited_write8(void *context,uint16_t reg,uint8_t value)
{
    Fixture *f=context;int rc=write8(context,reg,value);
    access_record(f,A_WRITE,8,reg,value);
    if(reg==0x42) {observer_boundary=0;observer_index_seen=0;}
    return rc;
}
static int audited_write16(void *context,uint16_t reg,uint16_t value)
{
    Fixture *f=context;int rc=write16(context,reg,value);
    access_record(f,A_WRITE,16,reg,value);
    if(reg==0x82 && !f->index && !(value&0x100)) {
        if(value&2)observer_boundary=AHV_EP0_TRACE_BOUNDARY_IN_SEND;
        else if((value&0x40) && f->pio.ep0_stage==AHV_MUSB_EP0_IN)
            observer_boundary=AHV_EP0_TRACE_BOUNDARY_SERVICE_RX;
    }
    return rc;
}
static uint32_t audited_write_fifo(void *context,uint16_t offset,const void *bytes,uint32_t n)
{
    Fixture *f=context;access_record(f,A_FIFO,0,offset,n);
    return write_fifo(context,offset,bytes,n);
}
static int audited_event(void *context,unsigned which)
{
    Fixture *f=context;access_record(f,A_EVENT,0,0,which);return event(context,which);
}
static void audit(Fixture *f)
{
    access_count=observer_boundary=observer_index_seen=observer_fault=0;
    f->pio.ops.read8=audited_read8;f->pio.ops.read16=audited_read16;
    f->pio.ops.write8=audited_write8;f->pio.ops.write16=audited_write16;
    f->pio.ops.write_fifo=audited_write_fifo;f->pio.sink.event=audited_event;
}
static unsigned access_find(unsigned start,unsigned operation,unsigned reg,unsigned value)
{
    for(unsigned i=start;i<access_count;++i)
        if(accesses[i].operation==operation && accesses[i].reg==reg && accesses[i].value==value)return i;
    assert(0);return 0;
}
static unsigned latch_reads(unsigned reg)
{
    unsigned count=0;
    for(unsigned i=0;i<access_count;++i)
        if(accesses[i].operation==A_READ && accesses[i].reg==reg)++count;
    return count;
}
static const AhvMusbEp0TraceEvent *snapshot(const AhvMusbEp0Trace *r,unsigned boundary,
                                          unsigned reg,int rc)
{
    for(unsigned i=0;i<r->count;++i) {
        const AhvMusbEp0TraceEvent *e=&r->events[i];
        if(e->kind==AHV_EP0_TRACE_SNAPSHOT && e->aux==(boundary<<8) && e->reg==reg && e->result==rc)return e;
    }
    return 0;
}
static void fresh_boundaries_and_accesses(void)
{
    Fixture f;initialize(&f);audit(&f);f.reply_length=18;f.control_presend_abort=1;
    const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
    unsigned service=access_find(0,A_WRITE,0x82,0x44);
    assert(accesses[service].width==16 && !accesses[service].index);
    assert(accesses[service+1].operation==A_READ && accesses[service+1].width==8 &&
           accesses[service+1].reg==0x42 && !accesses[service+1].value);
    assert(accesses[service+2].operation==A_READ && accesses[service+2].width==16 &&
           accesses[service+2].reg==0x82 && !accesses[service+2].value);
    assert(accesses[service+3].operation==A_WRITE && accesses[service+3].width==8 &&
           accesses[service+3].reg==0x42 && accesses[service+3].value==5);
    unsigned fifo=access_find(service+4,A_FIFO,0,18);
    unsigned send=access_find(fifo+1,A_WRITE,0x82,0x0e);
    assert(accesses[send].width==16 && !accesses[send].index);
    assert(accesses[send+1].operation==A_READ && accesses[send+1].width==8 &&
           accesses[send+1].reg==0x42 && !accesses[send+1].value);
    assert(accesses[send+2].operation==A_READ && accesses[send+2].width==16 &&
           accesses[send+2].reg==0x82 && accesses[send+2].value==0x0a);
    assert(accesses[send+3].operation==A_WRITE && accesses[send+3].width==8 &&
           accesses[send+3].reg==0x42 && accesses[send+3].value==5);
    assert(latch_reads(0x4c)==1 && latch_reads(0x44)==1 && latch_reads(0x46)==1);
    assert(!f.acks && f.pio.endpoints[AHV_USB_ENDPOINTS].pending);
    unsigned reset_begin=access_count,generation=f.pio.control_generation;f.usb=4;poll(&f);
    unsigned reset_csr=access_find(reset_begin,A_READ,0x82,0x0a);
    unsigned cancellation=access_find(reset_csr+1,A_EVENT,0,0);
    unsigned flush=access_find(cancellation+1,A_WRITE,0x82,0x1c0);
    assert(reset_csr<cancellation && cancellation<flush);
    assert(accesses[reset_csr].width==16 && !accesses[reset_csr].index &&
           accesses[reset_csr].generation==generation);
    assert(latch_reads(0x4c)==2 && latch_reads(0x44)==2 && latch_reads(0x46)==2 && f.index==5);
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    const AhvMusbEp0TraceEvent *e=snapshot(r,AHV_EP0_TRACE_BOUNDARY_SERVICE_RX,0x82,0);
    assert(e && e->value_valid && !e->value && e->csr_valid && !e->csr && e->csr_ticks<e->ticks);
    assert(e->sequence<find(r,AHV_EP0_TRACE_FIFO_WRITE,0,18,0)->sequence);
    e=snapshot(r,AHV_EP0_TRACE_BOUNDARY_IN_SEND,0x82,0);
    assert(e && e->value_valid && e->value==0x0a && e->csr==0x0a);
    e=snapshot(r,AHV_EP0_TRACE_BOUNDARY_RESET_ENTRY,0x82,0);
    assert(e && e->value_valid && e->value==0x0a && e->control_generation==generation);
    assert(e->sequence<find(r,AHV_EP0_TRACE_RESET,0,0,0)->sequence);
    assert(r->capacity==512 && sizeof(AhvMusbEp0TraceEvent)==80 && sizeof(*r)==40992 && !r->overflow);
}
static void observer_failures_are_evidence_only(void)
{
    for(unsigned fault=1;fault<=4;++fault) {
        Fixture f;initialize(&f);audit(&f);observer_fault=fault;f.reply_length=18;
        const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
        assert(!f.pio.error && !f.acks && f.index==5 && f.fifo_length[0]==18 &&
               f.pio.endpoints[AHV_USB_ENDPOINTS].pending && f.epwords[0][1]==0x0a);
        const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
        for(unsigned i=0;i<r->count;++i)assert(r->events[i].kind!=AHV_EP0_TRACE_FIRST_ERROR);
        unsigned boundary=AHV_EP0_TRACE_BOUNDARY_SERVICE_RX;
        const AhvMusbEp0TraceEvent *e=snapshot(r,boundary,fault==3||fault==4?0x82:0x42,
                                             fault==1||fault==3?AHV_USB_IO:0);
        assert(e);
        if(fault==1 || fault==3)assert(!e->value_valid && !e->value);
        if(fault==2) {assert(e->value_valid && e->value==3);assert(!snapshot(r,boundary,0x82,0));}
        if(fault==4)assert(e->value_valid && e->value==1); /* No waiting or clearing. */
    }
}
static unsigned reset_fault,reset_index_reads,reset_index_writes;
static int reset_read8(void *context,uint16_t reg,uint8_t *out)
{
    int rc=read8(context,reg,out);
    if(reg==0x42 && ++reset_index_reads==1 && reset_fault==1) {*out=0xee;return AHV_USB_IO;}
    return rc;
}
static int reset_write8(void *context,uint16_t reg,uint8_t value)
{
    int rc=write8(context,reg,value);
    if(reg==0x42) {
        ++reset_index_writes;
        if((reset_index_writes==1 && reset_fault==2) || (reset_index_writes==2 && reset_fault==3))
            return AHV_USB_IO; /* The write may have applied despite failure. */
    }
    return rc;
}
static void reset_snapshot_restores_or_fails_closed(void)
{
    for(unsigned fault=1;fault<=3;++fault) {
        Fixture f;initialize(&f);f.reply_length=18;
        const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
        reset_fault=fault;reset_index_reads=reset_index_writes=0;
        f.pio.ops.read8=reset_read8;f.pio.ops.write8=reset_write8;f.usb=4;
        int rc=ahv_musb_pio_poll(&f.pio);
        const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
        assert(f.index==5 && !f.pio.polling);
        if(fault<3) {
            assert(!rc && !f.pio.error && f.events==1 && f.pio.report.resets==1);
            for(unsigned i=0;i<r->count;++i)assert(r->events[i].kind!=AHV_EP0_TRACE_FIRST_ERROR);
        } else {
            assert(rc==AHV_USB_IO && f.pio.error==AHV_USB_IO && !f.events && !f.pio.report.resets);
            const AhvMusbEp0TraceEvent *e=find(r,AHV_EP0_TRACE_FIRST_ERROR,0x42,5,AHV_USB_IO);
            assert(e && e->source==AHV_EP0_TRACE_SOURCE_WRITE8 && e->value_valid);
        }
    }
}
static void packet_abort_and_snapshot(void)
{
    Fixture f;initialize(&f);f.reply_length=18;f.control_presend_abort=1;
    const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);
    assert(f.pio.endpoints[AHV_USB_ENDPOINTS].pending && !f.acks);
    poll(&f); /* Existing next ordinary CSR read; no invented handshake. */
    ack(&f,0);poll(&f);
    assert(f.acks==1 && f.replies[0].actual==18);
    incoming(&f,0,0,0,0);poll(&f);
    incoming(&f,0,get,8,0);poll(&f);
    assert(!ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED));
    unsigned mmio=f.mmio,reads=f.fifo_reads,writes=f.fifo_writes;
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    assert(r->abi_version==1 && r->frozen && !r->overflow && r->count<r->capacity);
    assert(f.mmio==mmio && f.fifo_reads==reads && f.fifo_writes==writes);
    const AhvMusbEp0TraceEvent *setup=find(r,AHV_EP0_TRACE_SETUP,0,0x01000680,0);
    assert(setup && setup->aux==0x00400000 && setup->source==AHV_EP0_TRACE_SOURCE_SAVED_SETUP);
    const AhvMusbEp0TraceEvent *guard=find(r,AHV_EP0_TRACE_FLUSH_GUARD,0x82,1,0);
    assert(guard && guard->value_valid && guard->csr_valid && guard->csr==1);
    const AhvMusbEp0TraceEvent *fifo=find(r,AHV_EP0_TRACE_FIFO_WRITE,0,18,0);
    assert(fifo && fifo->aux==18 && (fifo->state&8) && fifo->packet_bytes==18);
    const AhvMusbEp0TraceEvent *command=find(r,AHV_EP0_TRACE_COMMAND,0x82,0x0e,0);
    assert(command && command->source==AHV_EP0_TRACE_SOURCE_WRITE16 && command->value_valid);
    assert(command->csr_ticks<command->ticks); /* Cached observation is explicitly older. */
    assert(find(r,AHV_EP0_TRACE_COMMAND,0x82,0x1c0,0)); /* Ordinary abort still really flushes. */
    assert(find(r,AHV_EP0_TRACE_COMMAND,0x44,1,0));
    assert(find(r,AHV_EP0_TRACE_ACK_EXIT,0,18,0));
    assert(find(r,AHV_EP0_TRACE_NEXT_POLL,0,1,0));
    for(unsigned i=0;i<r->count;++i) {
        const AhvMusbEp0TraceEvent *e=&r->events[i];
        if(e->kind==AHV_EP0_TRACE_COMMAND && e->reg==0x82 && (e->state&2))
            assert(!(e->value&0x100)); /* Trace never changes the narrow cancellation repair. */
        if(i)assert(e->sequence>r->events[i-1].sequence && e->ticks>r->events[i-1].ticks);
    }
}
static int failed_csr_read(void *context,uint16_t reg,uint16_t *out)
{
    if(reg==0x82 && !((Fixture *)context)->index) {*out=0xbeef;return AHV_USB_IO;}
    return read16(context,reg,out);
}
static int failed_send_write(void *context,uint16_t reg,uint16_t value)
{
    int rc=write16(context,reg,value);
    return reg==0x82 && !((Fixture *)context)->index && (value&2)?AHV_USB_IO:rc;
}
static uint32_t short_fifo(void *context,uint16_t offset,const void *buffer,uint32_t n)
{return write_fifo(context,offset,buffer,n?n-1:0);}
static void failure_provenance(void)
{
    for(unsigned which=0;which<2;++which) {
        Fixture f;initialize(&f);reply(&f,18,0);
        f.epwords[0][1]=(uint16_t)(which?3:0);
        f.pio.dispatching_setup=1;f.pio.ep0_hold_rx=1;f.pio.ep0_stage=AHV_MUSB_EP0_IN;
        unsigned csr_writes=f.ep0_csr_writes,irq_clears=f.ep0_irq_clears;
        assert(ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED)==AHV_USB_IO);
        const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
        const AhvMusbEp0TraceEvent *e=find(r,AHV_EP0_TRACE_FLUSH_GUARD,0x82,which?3:0,0);
        assert(e && e->value_valid && (e->state&3)==3);
        e=find(r,AHV_EP0_TRACE_FIRST_ERROR,0,0,AHV_USB_IO);
        assert(e && e->source==AHV_EP0_TRACE_SOURCE_STATE && e->error==AHV_USB_IO);
        assert(f.ep0_csr_writes==csr_writes && f.ep0_irq_clears==irq_clears && !f.replies[0].completed);
    }
    Fixture f;initialize(&f);f.pio.ops.read16=failed_csr_read;
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO);
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    const AhvMusbEp0TraceEvent *e=find(r,AHV_EP0_TRACE_FIRST_ERROR,0x82,0,AHV_USB_IO);
    assert(e && !e->value_valid && e->source==AHV_EP0_TRACE_SOURCE_READ16);
    e=find(r,AHV_EP0_TRACE_READ,0x82,0,AHV_USB_IO);
    assert(e && !e->value_valid); /* Callback's bogus output never becomes an observation. */
    initialize(&f);f.reply_length=18;f.pio.ops.write_fifo=short_fifo;
    const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO);
    r=ahv_musb_pio_ep0_trace_freeze();
    e=find(r,AHV_EP0_TRACE_FIFO_WRITE,0,17,AHV_USB_IO);assert(e && e->aux==18 && !f.acks);
    initialize(&f);f.reply_length=18;f.pio.ops.write16=failed_send_write;
    incoming(&f,0,get,8,0);assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO);
    r=ahv_musb_pio_ep0_trace_freeze();
    e=find(r,AHV_EP0_TRACE_COMMAND,0x82,0x0e,AHV_USB_IO);
    assert(e && e->value_valid); /* Known issued value, not a successful silicon readback. */
    e=find(r,AHV_EP0_TRACE_FIRST_ERROR,0x82,0x0e,AHV_USB_IO);
    assert(e && e->source==AHV_EP0_TRACE_SOURCE_WRITE16);
}
static void address_and_bounded_overflow(void)
{
    Fixture f;initialize(&f);
    const uint8_t set[8]={0,5,17,0,0,0,0,0};incoming(&f,0,set,8,0);poll(&f);
    poll(&f);assert(!f.pio.address);ack(&f,0);poll(&f);assert(f.pio.address==17);
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    assert(find(r,AHV_EP0_TRACE_COMMAND,0x82,0x4c,0));
    assert(find(r,AHV_EP0_TRACE_COMMAND,0x98,17,0));
    assert(find(r,AHV_EP0_TRACE_READ,0x98,17,0));
    assert(find(r,AHV_EP0_TRACE_ADDRESS_STAGE,0,17,0));
    const AhvMusbEp0TraceEvent *e=find(r,AHV_EP0_TRACE_ADDRESS_APPLY,0,17,0);
    assert(e && e->aux==17 && e->address==17);
    initialize(&f);AhvUsbTransport t=ahv_musb_pio_transport(&f.pio);
    unsigned initial=ahv_musb_pio_ep0_trace_freeze()->count;
    assert(initial<201);initialize(&f);t=ahv_musb_pio_transport(&f.pio);
    unsigned retained_mmio=f.mmio;
    for(unsigned i=initial;i<201;++i)assert(!t.stage_address(t.context,(uint8_t)(i%128)));
    r=ahv_musb_pio_ep0_trace_freeze();
    assert(r->count==201 && r->attempted==201 && !r->overflow && r->capacity==512);
    assert(r->events[200].sequence==201 && f.mmio==retained_mmio);
    initialize(&f);t=ahv_musb_pio_transport(&f.pio);
    assert(!ahv_musb_pio_ep0_trace_tail());
    unsigned mmio=f.mmio;
    for(unsigned i=0;i<AHV_EP0_TRACE_CAPACITY+30u;++i)assert(!t.stage_address(t.context,(uint8_t)(i%128)));
    r=ahv_musb_pio_ep0_trace_freeze();
    assert(r->count==AHV_EP0_TRACE_CAPACITY && r->overflow && r->attempted==r->count+r->overflow);
    assert(r->events[0].sequence==1 && f.mmio==mmio);
    for(unsigned i=0;i<r->count;++i)assert(r->events[i].sequence==i+1u);
    const AhvMusbEp0TraceTail *tail=ahv_musb_pio_ep0_trace_tail();
    assert(tail && tail->abi_version==1 && tail->bytes==5224 && tail->capacity==64 &&
           tail->count==64 && tail->next==r->attempted%64u && !tail->first_error_valid);
    for(unsigned i=0;i<tail->count;++i) {
        const AhvMusbEp0TraceEvent *last=&tail->events[(tail->next+i)%64u];
        assert(last->sequence==r->attempted-63u+i);
        if(last->sequence<=r->count)
            assert(!memcmp(last,&r->events[last->sequence-1u],sizeof(*last)));
    }
    AhvMusbEp0Trace copy=*r;AhvMusbEp0TraceTail tail_copy=*tail;
    assert(!t.stage_address(t.context,1));
    assert(!memcmp(&copy,r,sizeof(copy)) && !memcmp(&tail_copy,tail,sizeof(tail_copy)) && f.mmio==mmio);
}
static void late_first_error_survives_tail_wrap(void)
{
    Fixture f;initialize(&f);AhvUsbTransport t=ahv_musb_pio_transport(&f.pio);
    unsigned mmio=f.mmio;
    for(unsigned i=0;i<AHV_EP0_TRACE_CAPACITY+40u;++i)
        assert(!t.stage_address(t.context,(uint8_t)(i%128)));
    assert(f.mmio==mmio && !ahv_musb_pio_ep0_trace_tail());
    f.pio.ops.read16=failed_csr_read;
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO);
    unsigned fault_mmio=f.mmio;
    /* Real sticky failure; subsequent original stage calls log their actual
     * error without touching the controller or clearing the operation error. */
    for(unsigned i=0;i<AHV_EP0_TRACE_TAIL_CAPACITY+20u;++i)
        assert(t.stage_address(t.context,(uint8_t)(i%128))==AHV_USB_IO);
    assert(f.mmio==fault_mmio && f.pio.error==AHV_USB_IO);
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    const AhvMusbEp0TraceTail *tail=ahv_musb_pio_ep0_trace_tail();
    assert(r->count==512 && r->overflow==r->attempted-512 && tail->count==64 &&
           tail->first_error_valid==1);
    const AhvMusbEp0TraceEvent *e=&tail->first_error;
    assert(e->sequence>512 && e->kind==AHV_EP0_TRACE_FIRST_ERROR &&
           e->source==AHV_EP0_TRACE_SOURCE_READ16 && e->reg==0x82 &&
           !e->value_valid && !e->value && e->result==AHV_USB_IO && e->error==AHV_USB_IO);
    for(unsigned i=0;i<r->count;++i)assert(r->events[i].kind!=AHV_EP0_TRACE_FIRST_ERROR);
    for(unsigned i=0;i<tail->count;++i) {
        const AhvMusbEp0TraceEvent *last=&tail->events[(tail->next+i)%64u];
        assert(last->sequence==r->attempted-63u+i && last->sequence>e->sequence &&
               last->kind==AHV_EP0_TRACE_ADDRESS_STAGE && last->result==AHV_USB_IO);
    }
    AhvMusbEp0TraceTail copy=*tail;
    assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO);
    assert(t.stage_address(t.context,1)==AHV_USB_IO);
    assert(!memcmp(&copy,tail,sizeof(copy)) && f.mmio==fault_mmio);
    initialize(&f);assert(!ahv_musb_pio_ep0_trace_tail());
    r=ahv_musb_pio_ep0_trace_freeze();tail=ahv_musb_pio_ep0_trace_tail();
    assert(!tail->first_error_valid && tail->count==r->count && tail->next==r->count);
}
static int bulk_next_io(void *context,uint8_t ep,void *bytes,uint32_t capacity,uint32_t *actual)
{return ep==0x83?AHV_USB_IO:next_in(context,ep,bytes,capacity,actual);}
static int bulk_out_io(void *context,uint8_t ep,const void *bytes,uint32_t n)
{return ep==2?AHV_USB_IO:out(context,ep,bytes,n);}
static int bulk_ack_io(void *context,uint8_t ep)
{return ep==0x83?AHV_USB_IO:ack_in(context,ep);}
static void bulk_failure_breadcrumbs(void)
{
    /* Actual PIO control flow, independently forcing each software/hardware
     * result. A breadcrumb explains the observed operation; FIRST_ERROR is
     * still assigned only by the unchanged real failure path. */
    for(unsigned which=0;which<7;++which) {
        Fixture f;initialize(&f);
        assert(!ahv_usb_controller_configuration(&f.controller,1));
        uint8_t address=(which==1 || which==3 || which==5)?2:0x83;
        assert(!ahv_usb_controller_activate(&f.controller,address,2,64,0));
        Request request={.length=20};
        uint8_t bytes[20];memset(bytes,0x55,sizeof(bytes));
        unsigned kind,reg,value,expected,valid=1;
        if(which==0 || which==1) {
            reg=which?0x86:0x82;value=which?8:0x80;
            f.epwords[address&15u][which?3:1]=(uint16_t)value;
            kind=AHV_EP0_TRACE_BULK_GUARD;expected=which?0x10c:0x80;
        } else if(which==2 || which==3) {
            assert(!ahv_usb_controller_submit(&f.controller,address,&request,20,0,0));
            if(which==3)incoming(&f,2,bytes,20,0);
            f.fail_fifo=1;kind=which==2?AHV_EP0_TRACE_BULK_FIFO_WRITE:AHV_EP0_TRACE_BULK_FIFO_READ;
            reg=(address&15u)*4u;value=19;expected=20;
        } else if(which==4) {
            f.pio.sink.next_in=bulk_next_io;
            kind=AHV_EP0_TRACE_BULK_NEXT_IN;reg=value=0;expected=64;valid=0;
        } else if(which==5) {
            incoming(&f,2,bytes,20,0);f.pio.sink.out=bulk_out_io;
            kind=AHV_EP0_TRACE_BULK_OUT;reg=0;value=expected=20;
        } else {
            assert(!ahv_usb_controller_submit(&f.controller,address,&request,20,0,0));
            poll(&f);ack(&f,3);f.pio.sink.ack_in=bulk_ack_io;
            kind=AHV_EP0_TRACE_BULK_ACK;reg=0;value=expected=20;
        }
        assert(ahv_musb_pio_poll(&f.pio)==AHV_USB_IO && f.pio.error==AHV_USB_IO && f.index==5);
        const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
        const AhvMusbEp0TraceTail *tail=ahv_musb_pio_ep0_trace_tail();
        const AhvMusbPacketTrace *packets=ahv_musb_pio_packet_trace();
        if(which==2 || which==3)assert(!packets->count && !packets->attempted);
        if(which==5 || which==6)assert(packets->count==1 && packets->attempted==1);
        const AhvMusbEp0TraceEvent *e=find(r,kind,reg,value,AHV_USB_IO);
        assert(e && (e->aux&255u)==address && (e->aux>>8)==expected && e->value_valid==valid && !e->error);
        const AhvMusbEp0TraceEvent *first=&tail->first_error;
        assert(tail->first_error_valid && first->kind==AHV_EP0_TRACE_FIRST_ERROR &&
               first->result==AHV_USB_IO && first->error==AHV_USB_IO && e->sequence+1u==first->sequence);
        assert(first->source==AHV_EP0_TRACE_SOURCE_STATE && !first->reg);
        if(which<2) {
            const AhvMusbEp0TraceEvent *read=find(r,AHV_EP0_TRACE_BULK_CSR,reg,value,0);
            assert(read && read->value_valid && read->aux==address && read->sequence<e->sequence &&
                   read->source==AHV_EP0_TRACE_SOURCE_READ16);
            assert(!f.fifo_reads && !f.fifo_writes);
        }
    }
}
static void bulk_success_and_idle_suppression(void)
{
    Fixture f;initialize(&f);
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    assert(!ahv_usb_controller_activate(&f.controller,2,2,64,0));
    for(unsigned i=0;i<80;++i)poll(&f); /* No queue: no NOT_READY sink flood. */
    Request in={.length=20},receive={.length=20};
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&in,20,0,0));
    assert(!ahv_usb_controller_submit(&f.controller,2,&receive,20,0,0));
    uint8_t bytes[20];memset(bytes,0x55,sizeof(bytes));incoming(&f,2,bytes,20,0);poll(&f);
    ack(&f,3);poll(&f);
    assert(in.completed==1 && receive.completed==1 && in.actual==20 && receive.actual==20 &&
           !in.status && !receive.status);
    for(unsigned i=0;i<80;++i)poll(&f);
    const AhvMusbEp0Trace *r=ahv_musb_pio_ep0_trace_freeze();
    assert(!r->overflow && r->count<128 && !ahv_musb_pio_ep0_trace_tail()->first_error_valid);
    unsigned next=0,out_count=0,acks=0;
    for(unsigned i=0;i<r->count;++i) {
        const AhvMusbEp0TraceEvent *e=&r->events[i];
        if(e->kind==AHV_EP0_TRACE_BULK_NEXT_IN) {++next;assert(!e->result && e->value==20 && e->aux==((64u<<8)|0x83u));}
        if(e->kind==AHV_EP0_TRACE_BULK_OUT) {++out_count;assert(!e->result && e->value==20 && e->aux==((20u<<8)|2u));}
        if(e->kind==AHV_EP0_TRACE_BULK_ACK) {++acks;assert(!e->result && e->value==20 && e->aux==((20u<<8)|0x83u));}
    }
    assert(next==1 && out_count==1 && acks==1);
    assert(find(r,AHV_EP0_TRACE_BULK_FIFO_READ,8,20,0));
    assert(find(r,AHV_EP0_TRACE_BULK_FIFO_WRITE,12,20,0));
}
static void first_bulk_packet_capture(void)
{
    Fixture f;initialize(&f);
    assert(!ahv_musb_pio_packet_trace());
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    assert(!ahv_usb_controller_activate(&f.controller,2,2,64,0));
    const unsigned lengths[12]={17,20,28,36,64,1,17,64,28,36,20,64};
    uint32_t generations[8];
    for(unsigned i=0;i<12;++i) {
        unsigned length=lengths[i];Request request={.length=length};uint8_t bytes[64];
        for(unsigned n=0;n<length;++n)bytes[n]=request.bytes[n]=(uint8_t)(40u+10u*i+n);
        uint8_t ep=(uint8_t)(i&1u?0x83:2);
        if(i<8)generations[i]=f.pio.endpoints[(ep&15u)+((ep&0x80u)?6:0)].generation;
        assert(!ahv_usb_controller_submit(&f.controller,ep,&request,length,0,0));
        if(ep==2)incoming(&f,2,bytes,length,0);
        poll(&f);
        if(ep==0x83) {ack(&f,3);poll(&f);}
        assert(request.completed==1 && request.actual==length && !request.status);
        if(i==3) {f.usb=4;poll(&f);} /* Bus reset must not discard early packets. */
    }
    const AhvMusbEp0Trace *head=ahv_musb_pio_ep0_trace_freeze();
    const AhvMusbPacketTrace *packets=ahv_musb_pio_packet_trace();
    assert(packets && packets->abi_version==1 && packets->bytes==792 && packets->capacity==8 &&
           packets->count==8 && packets->attempted==12 && packets->overflow==4);
    assert(sizeof(AhvMusbPacketTraceEvent)==96 && !head->overflow);
    for(unsigned i=0;i<8;++i) {
        const AhvMusbPacketTraceEvent *e=&packets->events[i];
        assert(e->direction==(i&1u) && e->endpoint==(i&1u?0x83:2) && e->length==lengths[i] &&
               e->endpoint_generation==generations[i] && e->sequence && e->sequence<=head->count);
        const AhvMusbEp0TraceEvent *row=&head->events[e->sequence-1u];
        assert(row->sequence==e->sequence && row->ticks==e->ticks && row->poll==e->poll &&
               row->control_generation==e->control_generation && !row->result && row->value==lengths[i] &&
               row->kind==(i&1u?AHV_EP0_TRACE_BULK_FIFO_WRITE:AHV_EP0_TRACE_BULK_FIFO_READ) &&
               (row->aux&255u)==e->endpoint);
        for(unsigned n=0;n<lengths[i];++n)assert(e->data[n]==40u+10u*i+n);
        for(unsigned n=lengths[i];n<64;++n)assert(!e->data[n]);
        if(i)assert(e->sequence>packets->events[i-1].sequence && e->ticks>packets->events[i-1].ticks);
    }
    assert(packets->events[4].control_generation>packets->events[3].control_generation);
    AhvMusbPacketTrace copy=*packets;
    Request after={.length=20};uint8_t bytes[20];memset(bytes,0x77,sizeof(bytes));
    assert(!ahv_usb_controller_submit(&f.controller,2,&after,20,0,0));incoming(&f,2,bytes,20,0);poll(&f);
    assert(after.completed==1 && after.actual==20 && !memcmp(&copy,packets,sizeof(copy)));
    initialize(&f);assert(!ahv_musb_pio_packet_trace());
    (void)ahv_musb_pio_ep0_trace_freeze();packets=ahv_musb_pio_packet_trace();
    assert(!packets->count && !packets->attempted && !packets->overflow);
}
static void packet_capture_eligibility_and_head_overflow(void)
{
    Fixture f;initialize(&f);
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    assert(!ahv_usb_controller_activate(&f.controller,2,2,64,0));
    Request zero_in={0},zero_out={.length=20};
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&zero_in,0,0,0));poll(&f);ack(&f,3);poll(&f);
    assert(zero_in.completed==1 && !zero_in.actual);
    assert(!ahv_usb_controller_submit(&f.controller,2,&zero_out,20,0,0));incoming(&f,2,0,0,0);poll(&f);
    assert(zero_out.completed==1 && !zero_out.actual);
    (void)ahv_musb_pio_ep0_trace_freeze();
    assert(!ahv_musb_pio_packet_trace()->count && !ahv_musb_pio_packet_trace()->attempted);
    initialize(&f);
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    AhvUsbTransport t=ahv_musb_pio_transport(&f.pio);
    for(unsigned i=0;i<600;++i)assert(!t.stage_address(t.context,(uint8_t)(i%128)));
    Request request={.length=20};for(unsigned i=0;i<20;++i)request.bytes[i]=(uint8_t)(0xf0+i);
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&request,20,0,0));poll(&f);
    const AhvMusbEp0Trace *head=ahv_musb_pio_ep0_trace_freeze();
    const AhvMusbPacketTrace *packets=ahv_musb_pio_packet_trace();
    const AhvMusbEp0TraceTail *tail=ahv_musb_pio_ep0_trace_tail();
    assert(head->overflow && packets->count==1 && packets->attempted==1 && !packets->overflow &&
           packets->events[0].sequence>512 && !memcmp(packets->events[0].data,request.bytes,20));
    unsigned matched=0;
    for(unsigned i=0;i<tail->count;++i)if(tail->events[i].sequence==packets->events[0].sequence) {
        assert(tail->events[i].ticks==packets->events[0].ticks &&
               tail->events[i].kind==AHV_EP0_TRACE_BULK_FIFO_WRITE);++matched;
    }
    assert(matched==1); /* FIFO publication captured; not a request ACK. */
    assert(!request.completed && !request.actual && f.pio.endpoints[9].pending && !f.acks);
}
#endif
static unsigned signature(const void *data,unsigned bytes,unsigned hash)
{
    const uint8_t *p=data;
    for(unsigned i=0;i<bytes;++i)hash=(hash^p[i])*16777619u;
    return hash;
}
static void unchanged_operations(void)
{
    Fixture f;initialize(&f);f.reply_length=18;f.control_presend_abort=1;
    const uint8_t get[8]={0x80,6,0,1,0,0,64,0};incoming(&f,0,get,8,0);poll(&f);poll(&f);
    ack(&f,0);poll(&f);incoming(&f,0,0,0,0);poll(&f);
    const uint8_t set[8]={0,5,17,0,0,0,0,0};incoming(&f,0,set,8,0);poll(&f);poll(&f);
    ack(&f,0);poll(&f);incoming(&f,0,get,8,0);poll(&f);
    assert(!ahv_usb_controller_abort(&f.controller,0x80,AHV_USB_CANCELLED));
    f.usb=4;poll(&f);
    unsigned hash=signature(f.common,sizeof(f.common),2166136261u);
    hash=signature(f.epwords,sizeof(f.epwords),hash);hash=signature(f.epbytes,sizeof(f.epbytes),hash);
    hash=signature(f.fifo,sizeof(f.fifo),hash);hash=signature(f.fifo_length,sizeof(f.fifo_length),hash);
    printf("OP_SIGNATURE %08x fifo=%u/%u ack=%u completed=%u generation=%u\n",
        hash,f.fifo_reads,f.fifo_writes,f.acks,f.completions,f.pio.control_generation);
    printf("ACCESS_COUNTS reads=%u writes=%u\n",f.reads,f.writes);
}
static void unchanged_bulk_operations(void)
{
    Fixture f;initialize(&f);
    assert(!ahv_usb_controller_configuration(&f.controller,1));
    assert(!ahv_usb_controller_activate(&f.controller,0x83,2,64,0));
    assert(!ahv_usb_controller_activate(&f.controller,2,2,64,0));
    Request in={.length=20},receive={.length=20};
    for(unsigned i=0;i<20;++i)in.bytes[i]=(uint8_t)(0xa0+i);
    assert(!ahv_usb_controller_submit(&f.controller,0x83,&in,20,0,0));
    assert(!ahv_usb_controller_submit(&f.controller,2,&receive,20,0,0));
    uint8_t bytes[20];memset(bytes,0x55,sizeof(bytes));incoming(&f,2,bytes,20,0);poll(&f);
    ack(&f,3);poll(&f);poll(&f);
    assert(in.completed==1 && receive.completed==1 && in.actual==20 && receive.actual==20);
    unsigned hash=signature(f.common,sizeof(f.common),2166136261u);
    hash=signature(f.epwords,sizeof(f.epwords),hash);hash=signature(f.epbytes,sizeof(f.epbytes),hash);
    hash=signature(f.fifo,sizeof(f.fifo),hash);hash=signature(receive.bytes,20,hash);
    printf("BULK_OP_SIGNATURE %08x fifo=%u/%u ack=%u completed=%u generation=%u\n",
        hash,f.fifo_reads,f.fifo_writes,f.acks,f.completions,f.pio.control_generation);
    printf("BULK_ACCESS_COUNTS reads=%u writes=%u\n",f.reads,f.writes);
}
int main(void)
{
    unchanged_operations();unchanged_bulk_operations();
#if defined(AHV_USB_EP0_TRACE) && AHV_USB_EP0_TRACE == 1
    fresh_boundaries_and_accesses();observer_failures_are_evidence_only();
    reset_snapshot_restores_or_fails_closed();
    packet_abort_and_snapshot();failure_provenance();address_and_bounded_overflow();
    late_first_error_survives_tail_wrap();
    bulk_failure_breadcrumbs();bulk_success_and_idle_suppression();
    first_bulk_packet_capture();packet_capture_eligibility_and_head_overflow();
    puts("SYNTHETIC_USB_EP0_TRACE_PASS");
#else
    puts("SYNTHETIC_USB_EP0_TRACE_OFF_PASS");
#endif
    return 0;
}
