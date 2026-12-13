/* SPDX-License-Identifier: MIT */
/* Original explicit native parent: clock/PHY leases, finite FS PIO and the
 * hash-guarded stock-family adapter. Numeric MMIO facts belong to musb_pio.c.
 * No PMIC writes, host VBUS, DMA or Apple text modification. The three fixed
 * A64 analog serial transactions require whole-reset lifetime ownership. */
#include "native_transport.h"
#include "clock_native.h"
#include "native_publication.h"
#include "musb_pio.h"
#include "phy_serial.h"
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
#include "lockdown_connect_gate.h"
#if !defined(AHV_USB_TRANSPORT_HOST_TEST) && !defined(AHV_USB_LOCKDOWN_LISTENER_OBSERVER_ENTRY)
#error AHV_USB_LOCKDOWN_LISTENER_OBSERVER_ENTRY_required
#endif
#endif
/* Root owns the adapter entry. Same-loop gate recursion is proved in the
 * separate 7e18-usb-poll-timer-abi draft; no extra workloop is constructed. */
extern int ahv_usb_native_controller_serialized(int (*)(void *),void *);

static AhvMusbPio pio;
static AhvUsbPhySerial serial_state;
static AhvUsbPrint print;
static AhvUsbPhyCableRead measured_cable;
static uintptr_t musb;
static unsigned running,attempted,clock_claim,phy_claim,started,stopping,serial_phase;
static uint8_t cable_valid,cable_present,cable_notified;
static AhvUsbNativeTransportReport report={.abi_version=2,.bytes=sizeof(report)};

#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
/* One original transport lifetime, serialized by the retained family gate.
 * The separate observer publishes only a real LISTEN census result. This
 * hot path never scans proc/socket state or invokes a host service. */
static AhvLockdownConnectGate lockdown_gate;
static unsigned lockdown_initialized,lockdown_transition,lockdown_markers;
static uint32_t lockdown_offs,lockdown_ons,lockdown_nested;
static int lockdown_cancel_error;
#ifdef AHV_USB_TRANSPORT_HOST_TEST
extern uint64_t ahv_usb_transport_test_counter(void);
extern uint32_t ahv_usb_transport_test_frequency(void);
extern uint32_t ahv_usb_transport_test_listener(void);
#else
static uint64_t ahv_usb_transport_test_counter(void)
{
    uint32_t low,high;
    __asm__ volatile("mrrc p15,0,%0,%1,c14":"=r"(low),"=r"(high));
    return ((uint64_t)high<<32)|low;
}
static uint32_t ahv_usb_transport_test_frequency(void)
{uint32_t f;__asm__ volatile("mrc p15,0,%0,c14,c0,0":"=r"(f));return f;}
static uint32_t ahv_usb_transport_test_listener(void)
{
    return ((uint32_t (*)(void))(uintptr_t)
        AHV_USB_LOCKDOWN_LISTENER_OBSERVER_ENTRY)();
}
#endif
static int lockdown_result(int rc)
{return rc==AHV_LOCKDOWN_CONNECT_NOT_READY?AHV_USB_NOT_READY:rc;}
static int lockdown_raw(AhvUsbController *c,int on)
{
    int rc=c->transport.connect(c->transport.context,on);
    if(!rc)c->connected=(uint8_t)on;
    return rc;
}
static void lockdown_marker(const char *name,uint64_t now)
{
    if(print)print("AHV_USB_LOCKDOWN_GATE event=%s ticks=%08x:%08x listener=%u timeout=%u connected=%u uncertain=%u phase=%u\n",
        name,(uint32_t)(now>>32),(uint32_t)now,lockdown_gate.listener_observed,
        lockdown_gate.timed_out,pio.connected,pio.connection_uncertain,lockdown_gate.phase);
}
int ahv_usb_native_lockdown_connect_reconcile(AhvUsbController *c,int admission_on)
{
    if(!c || (admission_on!=0 && admission_on!=1))return AHV_USB_ARGUMENT;
    if(!lockdown_initialized)return AHV_USB_NOT_READY;
    /* Stock DISCONNECT/CONNECT can synchronously reenter our virtual hook on
     * this recursive family gate. The outer owner alone issues/acks a ticket.
     * OFF remains immediate; nested ON is held until clients have returned. */
    if(lockdown_transition) {
        ++lockdown_nested;
        if(lockdown_transition==AHV_LOCKDOWN_CONNECT_OFF && !admission_on) {
            int rc=lockdown_raw(c,0);if(rc)c->error=rc;
            return rc?rc:AHV_USB_NOT_READY;
        }
        return AHV_USB_NOT_READY;
    }
    uint64_t now=ahv_usb_transport_test_counter();
    AhvLockdownConnectInput in={now,1,ahv_usb_transport_test_frequency(),
        ahv_usb_transport_test_listener(),(uint32_t)admission_on,
        pio.connected,c->connected,pio.connection_uncertain};
    AhvLockdownConnectDecision decision;
    int rc=ahv_lockdown_connect_gate_step(&lockdown_gate,&in,&decision);
    if(rc) {
        rc=lockdown_result(rc);
        if(rc!=AHV_USB_NOT_READY)c->error=rc;
        return rc;
    }
    if(decision.listener_observed && !(lockdown_markers&1u)) {
        lockdown_markers|=1u;lockdown_marker("listener",now);
    }
    if(!decision.action)return c->connected?0:AHV_USB_NOT_READY;
    uint8_t requested=c->connect_requested;
    int recycle=decision.recycle && !lockdown_gate.recycle_completed;
    lockdown_transition=decision.action;
    if(decision.action==AHV_LOCKDOWN_CONNECT_OFF) {
        rc=recycle?ahv_usb_native_controller_lockdown_recycle(0):0;
        /* Even an unproven family drain must close the real electrical
         * admission. Never turn an error into a successful policy completion. */
        int off=lockdown_raw(c,0);if(!rc)rc=off;
        if(!rc && recycle) {
            for(unsigned i=0;i<AHV_USB_QUEUES;++i) {
                const AhvMusbPioEndpoint *ep=&pio.endpoints[i];
                if(ep->pending || ep->retry || ep->rx_held ||
                   ((i%AHV_USB_ENDPOINTS) && ep->enabled)) {rc=AHV_USB_BUSY;break;}
            }
            if(!rc && !c->stopped && !c->error)c->connect_requested=requested;
        }
        if(!rc)++lockdown_offs;
    } else {
        /* The restored pre-disconnect request lets the policy reach ON. The
         * real family must independently issue a fresh request now; an empty
         * configuration/pending function/force-off must not be bypassed. */
        if(recycle)c->connect_requested=0;
        rc=recycle?ahv_usb_native_controller_lockdown_recycle(1):0;
        if(!rc && (c->stopped || c->error || !c->connect_requested ||
           !c->planned || !c->descriptors_ready))rc=c->error?c->error:AHV_USB_NOT_READY;
        if(!rc)rc=lockdown_raw(c,1);
        if(!rc)++lockdown_ons;
    }
    lockdown_transition=0;
    int complete=ahv_lockdown_connect_gate_complete(&lockdown_gate,1,decision.ticket,
        ahv_usb_transport_test_counter(),pio.connected,c->connected,
        pio.connection_uncertain,rc);
    if(!rc)rc=lockdown_result(complete);
    if(rc) {c->error=rc;return rc;}
    lockdown_marker(decision.action==AHV_LOCKDOWN_CONNECT_ON?"attach":"off",
        lockdown_gate.last_tick);
    return c->connected?0:AHV_USB_NOT_READY;
}
void ahv_usb_native_lockdown_connect_dump(AhvUsbPrint logger)
{
    if(!logger)return;
    logger("AHV_USB_LOCKDOWN_GATE_REPORT initialized=%u generation=%u phase=%u listener=%u timeout=%u recycle=%u/%u pending=%u action=%u ons=%u offs=%u nested=%u connected=%u uncertain=%u fault=%u error=%d cancel=%d\n",
        lockdown_initialized,lockdown_gate.generation,lockdown_gate.phase,
        lockdown_gate.listener_observed,lockdown_gate.timed_out,
        lockdown_gate.recycle_started,lockdown_gate.recycle_completed,
        lockdown_gate.pending_ticket,lockdown_gate.pending_action,
        lockdown_ons,lockdown_offs,lockdown_nested,pio.connected,pio.connection_uncertain,
        lockdown_gate.fault,lockdown_gate.error,lockdown_cancel_error);
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
    logger("AHV_USB_LOCKDOWN_TIMED_RECONNECT seconds=%u limit=%u attempted=%u first_attached=%u first=%08x/%08x last=%08x/%08x settle_ms=250\n",AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS,AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT,lockdown_gate.timed_reconnects,lockdown_gate.first_attach_seen,(uint32_t)(lockdown_gate.first_attach_tick>>32),(uint32_t)lockdown_gate.first_attach_tick,(uint32_t)(lockdown_gate.last_attach_tick>>32),(uint32_t)lockdown_gate.last_attach_tick);
#endif
}
static void lockdown_cancel(void)
{
    if(lockdown_initialized)lockdown_cancel_error=lockdown_result(
        ahv_lockdown_connect_gate_cancel(&lockdown_gate,1));
}
#endif

#ifdef AHV_USB_TRANSPORT_HOST_TEST
extern uint32_t ahv_usb_transport_test_psr(void);
extern uint32_t ahv_usb_transport_test_lock(void);
extern void ahv_usb_transport_test_unlock(uint32_t);
extern int ahv_usb_transport_test_read(uintptr_t,unsigned,uint32_t *);
extern int ahv_usb_transport_test_write(uintptr_t,unsigned,uint32_t);
extern uint32_t ahv_usb_transport_test_fifo_read(uintptr_t,void *,uint32_t);
extern uint32_t ahv_usb_transport_test_fifo_write(uintptr_t,const void *,uint32_t);
extern void ahv_usb_transport_test_barrier(void);
#else
static uint32_t ahv_usb_transport_test_psr(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v;}
static uint32_t ahv_usb_transport_test_lock(void)
{uint32_t v;__asm__ volatile("mrs %0,cpsr\n cpsid i":"=r"(v)::"memory");return v;}
static void ahv_usb_transport_test_unlock(uint32_t v)
{__asm__ volatile("dsb sy\n msr cpsr_c,%0"::"r"(v):"memory");}
static void ahv_usb_transport_test_barrier(void)
{__asm__ volatile("dsb sy":::"memory");}
static int ahv_usb_transport_test_read(uintptr_t a,unsigned width,uint32_t *v)
{*v=width==1?*(volatile uint8_t *)a:width==2?*(volatile uint16_t *)a:*(volatile uint32_t *)a;return 0;}
static int ahv_usb_transport_test_write(uintptr_t a,unsigned width,uint32_t v)
{if(width==1)*(volatile uint8_t *)a=(uint8_t)v;else if(width==2)*(volatile uint16_t *)a=(uint16_t)v;else *(volatile uint32_t *)a=v;return 0;}
static uint32_t ahv_usb_transport_test_fifo_read(uintptr_t a,void *buffer,uint32_t n)
{
    uint8_t *b=buffer;uint32_t copied=0;
    while(n-copied>=4) {
        uint32_t v=*(volatile uint32_t *)a;
        for(unsigned i=0;i<4;++i)b[copied++]=(uint8_t)(v>>(8*i));
    }
    if(n-copied>=2) {
        uint16_t v=*(volatile uint16_t *)a;
        b[copied++]=(uint8_t)v;b[copied++]=(uint8_t)(v>>8);
    }
    if(copied<n)b[copied++]=*(volatile uint8_t *)a;
    return copied;
}
static uint32_t ahv_usb_transport_test_fifo_write(uintptr_t a,const void *buffer,uint32_t n)
{
    const uint8_t *b=buffer;uint32_t copied=0;
    while(n-copied>=4) {
        uint32_t v=0;for(unsigned i=0;i<4;++i)v|=(uint32_t)b[copied++]<<(8*i);
        *(volatile uint32_t *)a=v;
    }
    if(n-copied>=2) {
        uint16_t v=b[copied++];v|=(uint16_t)((uint16_t)b[copied++]<<8);
        *(volatile uint16_t *)a=v;
    }
    if(copied<n)*(volatile uint8_t *)a=b[copied++];
    return copied;
}
#endif
static int thread_context(void)
{
    uint32_t psr=ahv_usb_transport_test_psr();
    return !(psr&0x80u) && (psr&0x1fu)==0x13u;
}
static int begin(void)
{
    if(!thread_context())return AHV_USB_NOT_READY;
    uint32_t token=ahv_usb_transport_test_lock();
    int rc=running?AHV_USB_BUSY:0;if(!rc)running=1;
    ahv_usb_transport_test_unlock(token);return rc;
}
static void snapshot(void)
{
    const AhvUsbPublicationReport *p=ahv_usb_native_controller_report();
    const AhvMusbPioReport *h=ahv_musb_pio_report(&pio);
    report.mapped=musb!=0;report.clock_claim=clock_claim;report.phy_claim=phy_claim;
    report.started=started;report.stopping=stopping;
    report.publication_owned=p->owned;report.descriptors_ready=p->descriptors_ready;
    report.pending_functions=p->pending_functions;
    report.cable_valid=cable_valid;report.cable_present=cable_present;
    report.cable_notified=cable_notified;report.connected=h->connected;
    report.connection_uncertain=h->connection_uncertain;
    report.resets=h->resets;report.setups=h->setups;
    report.in_acks=h->in_acks;report.out_packets=h->out_packets;
    report.serial_initial=serial_state.initial;report.serial_latest=serial_state.latest;
    report.serial_issued=serial_state.issued;
    report.serial_reset_required=serial_state.reset_required;
    report.serial_pulses_attempted=serial_state.pulses_attempted;
    report.serial_pulses_completed=serial_state.pulses_completed;
    report.serial_transactions=serial_state.transactions_completed;
    report.serial_error=serial_state.error;
    report.serial_cleanup_error=serial_state.cleanup_error;
}
static int finish(int rc)
{
    snapshot();uint32_t token=ahv_usb_transport_test_lock();running=0;
    ahv_usb_transport_test_unlock(token);return rc;
}
static int sample_cable(void)
{
    uint8_t present=0;uint32_t token=ahv_usb_transport_test_lock();
    int rc=measured_cable?measured_cable(&present):AHV_USB_NOT_READY;
    ahv_usb_transport_test_unlock(token);
    if(!rc && present>1)rc=AHV_USB_ARGUMENT;
    report.cable_error=rc;cable_valid=(uint8_t)!rc;
    if(!rc)cable_present=present; /* Failed measurement is not absence. */
    return rc;
}
static int hardware_ready(void *context)
{
    (void)context;
    if(!musb || !clock_claim || !phy_claim)return 0;
    int rc=ahv_usb_clock_native_verify();report.clock_error=rc;
    if(rc)return 0;
    rc=ahv_usb_phy_native_verify_hardware();report.phy_error=rc;
    return !rc; /* Deliberately independent of cable for physical off/drain. */
}
static int cable_admission(void *context)
{
    (void)context;
    /* The full admission measurement is made in poll before native family
     * cable notification. Unknown truth closes admission, never emits absent. */
    return cable_valid && cable_present && !report.cable_error;
}
static void ordered(void)
{++report.barriers;ahv_usb_transport_test_barrier();}
static int byte_offset(uint16_t offset,int write)
{
    switch(offset) {
        case 0x40:case 0x42:case 0x43:case 0x4c:case 0x50:
        case 0x8c:case 0x8d:case 0x8e:case 0x8f:case 0x90:case 0x94:case 0x98:
            return 1;
        case 0x41:return !write; /* Never request host/session/VBUS. */
        default:return 0;
    }
}
static int half_offset(uint16_t offset,int write)
{
    switch(offset) {
        case 0x44:case 0x46:case 0x48:case 0x4a:case 0x80:case 0x82:
        case 0x84:case 0x86:case 0x92:case 0x96:return 1;
        case 0x88:return !write;
        default:return 0;
    }
}
static int access_ready(void)
{
    if(!musb || !clock_claim || !phy_claim)return AHV_USB_NOT_READY;
    int rc=ahv_usb_clock_native_verify();report.clock_error=rc;
    if(rc)return rc;
    rc=ahv_usb_phy_native_verify_hardware();report.phy_error=rc;return rc;
}
/* These callbacks admit only the serial command port inside our existing
 * Device page. No generic PHY access is exposed through the PIO transport. */
static int serial_exclusive(void *context)
{
    (void)context;
    if(!serial_phase || !running || started || pio.connected ||
       pio.connection_uncertain || ahv_usb_native_controller_report()->owned)
        return AHV_USB_BUSY;
    int rc=access_ready();if(rc)return rc;
    rc=ahv_usb_clock_native_phy0_exclusive();if(rc)return rc;
    uint32_t power=0;ordered();++report.mmio_reads;
    rc=ahv_usb_transport_test_read(musb+0x40,1,&power);ordered();
    return rc?rc:(power&0x40u)?AHV_USB_BUSY:0;
}
static int serial_read32(void *context,uint32_t *out)
{
    (void)context;if(!out || !serial_phase)return AHV_USB_ARGUMENT;
    int rc=access_ready();if(rc)return rc;
    ++report.mmio_reads;
    return ahv_usb_transport_test_read(musb+0x410,4,out);
}
static int serial_write32(void *context,uint32_t value)
{
    (void)context;if(!serial_phase)return AHV_USB_ARGUMENT;
    int rc=access_ready();if(rc)return rc;
    ++report.mmio_writes;
    return ahv_usb_transport_test_write(musb+0x410,4,value);
}
static int serial_read8(void *context,uint8_t *out)
{
    (void)context;if(!out || !serial_phase)return AHV_USB_ARGUMENT;
    int rc=access_ready();if(rc)return rc;
    uint32_t value=0;++report.mmio_reads;
    rc=ahv_usb_transport_test_read(musb+0x410,1,&value);
    if(!rc)*out=(uint8_t)value;
    return rc;
}
static int serial_write8(void *context,uint8_t value)
{
    (void)context;if(!serial_phase)return AHV_USB_ARGUMENT;
    int rc=access_ready();if(rc)return rc;
    ++report.mmio_writes;
    return ahv_usb_transport_test_write(musb+0x410,1,value);
}
static int serial_barrier(void *context)
{(void)context;ordered();return 0;}
static uint32_t serial_enter(void *context)
{(void)context;return ahv_usb_transport_test_lock();}
static void serial_leave(void *context,uint32_t token)
{(void)context;ahv_usb_transport_test_unlock(token);}
static int read_register(uint16_t offset,unsigned width,uint32_t *out)
{
    if(!out || !(width==1?byte_offset(offset,0):width==2 && half_offset(offset,0)))
        return AHV_USB_ARGUMENT;
    int rc=access_ready();if(rc)return rc;
    ordered();++report.mmio_reads;
    rc=ahv_usb_transport_test_read(musb+offset,width,out);ordered();return rc;
}
static int write_register(uint16_t offset,unsigned width,uint32_t value)
{
    if(!(width==1?byte_offset(offset,1):width==2 && half_offset(offset,1)))
        return AHV_USB_ARGUMENT;
    if(width==1) {
        if(value>255 || (offset==0x40 && (value&~0x41u)) ||
           (offset==0x42 && value>5) || (offset==0x43 && value) ||
           (offset==0x50 && (value&~0x27u)) ||
           ((offset>=0x8c && offset<=0x8f) && value) ||
           ((offset==0x90 || offset==0x94) && value!=3) ||
           (offset==0x98 && value>127))return AHV_USB_ARGUMENT;
    } else {
        if(value>65535 || ((offset==0x48 || offset==0x4a) && (value&~0x3fu)) ||
           ((offset==0x80 || offset==0x84) && value!=0 && value!=64) ||
           ((offset==0x92 || offset==0x96) && value>1016))return AHV_USB_ARGUMENT;
        if(offset==0x82) {
            uint32_t index=0;int rc=read_register(0x42,1,&index);
            if(rc)return rc;
            /* CSR0 and nonzero TXCSR share an address but have different
             * command bits. Neither mask permits DMA or automatic packets. */
            if(index>5 || (value&~(index?0x20ffu:0x01ffu)))
                return AHV_USB_ARGUMENT;
        } else if(offset==0x86 && (value&~0x11fdu))return AHV_USB_ARGUMENT;
    }
    int rc=access_ready();if(rc)return rc;
    ordered();++report.mmio_writes;
    rc=ahv_usb_transport_test_write(musb+offset,width,value);ordered();return rc;
}
static int read8(void *c,uint16_t offset,uint8_t *out)
{(void)c;uint32_t v=0;int rc=out?read_register(offset,1,&v):AHV_USB_ARGUMENT;if(!rc)*out=(uint8_t)v;return rc;}
static int read16(void *c,uint16_t offset,uint16_t *out)
{(void)c;uint32_t v=0;int rc=out?read_register(offset,2,&v):AHV_USB_ARGUMENT;if(!rc)*out=(uint16_t)v;return rc;}
static int write8(void *c,uint16_t offset,uint8_t value)
{(void)c;return write_register(offset,1,value);}
static int write16(void *c,uint16_t offset,uint16_t value)
{(void)c;return write_register(offset,2,value);}
static uint32_t read_fifo(void *c,uint16_t offset,void *bytes,uint32_t n)
{
    (void)c;if((offset&3u) || offset>20 || n>64 || (n && !bytes) || access_ready())return 0;
    if(!n)return 0;
    ordered();++report.fifo_reads;
    uint32_t copied=ahv_usb_transport_test_fifo_read(musb+offset,bytes,n);ordered();
    return copied<=n?copied:0;
}
static uint32_t write_fifo(void *c,uint16_t offset,const void *bytes,uint32_t n)
{
    (void)c;if((offset&3u) || offset>20 || n>64 || (n && !bytes) || access_ready())return 0;
    if(!n)return 0;
    ordered();++report.fifo_writes;
    uint32_t copied=ahv_usb_transport_test_fifo_write(musb+offset,bytes,n);ordered();
    return copied<=n?copied:0;
}
static int next_in(void *c,uint8_t ep,void *b,uint32_t n,uint32_t *actual)
{(void)c;return ahv_usb_native_controller_next_in(ep,b,n,actual);}
static int ack_in(void *c,uint8_t ep)
{(void)c;return ahv_usb_native_controller_ack_in(ep);}
static int out(void *c,uint8_t ep,const void *b,uint32_t n)
{(void)c;return ahv_usb_native_controller_out(ep,b,n);}
static int control(void *c,const void *b,int setup,uint32_t n)
{(void)c;return ahv_usb_native_controller_control(b,setup,n);}
static int event(void *c,unsigned e)
{(void)c;return ahv_usb_native_controller_event(e);}
static int cable_event(void *c,int present)
{
    (void)c;int rc=ahv_usb_native_controller_cable(present);
    if(!rc)cable_notified=(uint8_t)present;
    return rc;
}
static int cancel(void *c,uint8_t ep)
{(void)c;return ahv_usb_native_controller_cancel(ep);}
static int clear_halt(void *c)
{(void)c;return ahv_usb_native_controller_clear_control_halt();}
static int stop_action(void *context)
{
    (void)context;stopping=1;
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
    lockdown_cancel();
#endif
    int rc=ahv_usb_native_controller_stop();
    if(rc)return rc;
    rc=ahv_musb_pio_stop(&pio);return rc;
}
static int cleanup_inner(void)
{
    stopping=1;const AhvUsbPublicationReport *p=ahv_usb_native_controller_report();
    if(p->owned) {
        int rc=ahv_usb_native_controller_serialized(stop_action,0);
        /* Published stock owner/children remain reachable even after a real
         * disconnect and queue drain. Never give their clocks/PHY away. */
        return rc?rc:AHV_USB_BUSY;
    }
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
    /* No publication/workloop/timer exists on this pre-publication path. */
    lockdown_cancel();
#endif
    const AhvMusbPioReport *h=ahv_musb_pio_report(&pio);
    if(h->initialized) {
        int rc=ahv_musb_pio_stop(&pio);if(rc)return rc;
    } else if(h->connected || h->connection_uncertain)return AHV_USB_BUSY;
    if(serial_state.transport_owned) {
        serial_phase=1;
        int rc=ahv_usb_phy_serial_restore_command(&serial_state);
        serial_phase=0;
        if(rc)return rc;
    }
    /* Hidden analog changes have no supported inverse/readback. Even a
     * failed high write might have applied; keep prerequisites until reset. */
    if(serial_state.reset_required)return AHV_USB_BUSY;
    if(phy_claim) {
        int rc=ahv_usb_phy_native_cleanup();if(rc)return rc;
        const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
        if(r->owned || r->uncertain || r->active)return AHV_USB_BUSY;
        phy_claim=0;
    }
    if(clock_claim) {
        const AhvUsbPhyNativeReport *r=ahv_usb_phy_native_report();
        if(r->owned || r->uncertain || r->active)return AHV_USB_BUSY;
        int rc=ahv_usb_clock_native_cleanup();if(rc)return rc;
        clock_claim=0;
    }
    musb=0;started=0;attempted=0;cable_valid=cable_present=cable_notified=0;
    measured_cable=0;return 0;
}
static int failed_start(int rc)
{report.error=rc;report.cleanup_error=cleanup_inner();return finish(rc);}
int ahv_usb_native_transport_start(AhvUsbPrint logger,AhvUsbMapIO map,
    AhvUsbMapDevice device,AhvUsbPhyCableRead cable,const char *serial)
{
    if(!logger || !map || !device || !cable || !serial)return AHV_USB_ARGUMENT;
    for(unsigned i=0;i<40;++i) {
        unsigned ch=(unsigned char)serial[i];
        if(!((ch>='0' && ch<='9') || (ch>='a' && ch<='f') || (ch>='A' && ch<='F')))
            return AHV_USB_ARGUMENT;
    }
    if(serial[40])return AHV_USB_ARGUMENT;
    int rc=begin();if(rc)return rc;
    if(attempted || clock_claim || phy_claim || ahv_usb_native_controller_report()->owned)
        return finish(AHV_USB_BUSY);
    report=(AhvUsbNativeTransportReport){.abi_version=2,.bytes=sizeof(report),.attempts=1};
    pio=(AhvMusbPio){0};serial_state=(AhvUsbPhySerial){0};
    print=logger;measured_cable=cable;attempted=1;stopping=0;
    rc=sample_cable();if(rc)return failed_start(rc);
    if(!cable_present)return failed_start(AHV_USB_NOT_READY);
    rc=ahv_usb_clock_native_acquire(map,device);report.clock_error=rc;
    if(rc!=AHV_USB_BUSY)clock_claim=1;
    if(rc)return failed_start(rc);
    rc=ahv_usb_phy_native_acquire(map,device,cable);report.phy_error=rc;
    if(rc!=AHV_USB_BUSY)phy_claim=1;
    if(rc)return failed_start(rc);
    musb=map(0x01c19000u,4096);
    if(!musb || (musb&4095u) || musb>UINTPTR_MAX-4096u ||
       device(musb,0x01c19000u,0x01c1a000u,3)!=musb+4096u) {
        musb=0;return failed_start(AHV_USB_NOT_READY);
    }
    const AhvMusbPioOps ops={0,hardware_ready,cable_admission,read8,read16,
        write8,write16,read_fifo,write_fifo};
    const AhvMusbPioSink sink={0,next_in,ack_in,out,control,event,cable_event,cancel,clear_halt};
    rc=ahv_musb_pio_init(&pio,&ops,&sink);
    uint8_t index=0;
    if(!rc)rc=read8(0,0x42,&index);
    if(!rc && index>5)rc=AHV_USB_UNSUPPORTED;
    if(!rc)rc=ahv_musb_pio_prepare(&pio);
    if(rc)return failed_start(rc);
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE == 1
    rc=lockdown_result(ahv_lockdown_connect_gate_init(&lockdown_gate,1,
        ahv_usb_transport_test_counter(),ahv_usb_transport_test_frequency()));
    if(rc)return failed_start(rc);
    lockdown_initialized=1;lockdown_marker("held",lockdown_gate.start_tick);
#endif
    const AhvUsbPhySerialOps serial_ops={0,serial_read32,serial_write32,
        serial_read8,serial_write8,serial_barrier,serial_enter,serial_leave,
        serial_exclusive};
    serial_phase=1;
    rc=ahv_usb_phy_serial_apply(&serial_state,&serial_ops);
    if(!rc)rc=ahv_usb_phy_serial_verify_command(&serial_state);
    serial_phase=0;
    print("AHV_USB_NATIVE_PHY_SERIAL rc=%d initial=%08x latest=%08x issued=%u pulses=%u/%u transactions=%u reset-required=%u hidden-readback=unavailable\n",
        rc,serial_state.initial,serial_state.latest,serial_state.issued,
        serial_state.pulses_completed,serial_state.pulses_attempted,
        serial_state.transactions_completed,serial_state.reset_required);
    if(rc)return failed_start(rc);
    uint8_t power=0,devctl=0;
    rc=read8(0,0x40,&power);
    if(!rc)rc=read8(0,0x41,&devctl);
    report.controller_power=power;report.controller_devctl=devctl;
    if(rc)return failed_start(rc);
    AhvUsbTransport transport=ahv_musb_pio_transport(&pio);
    print("AHV_USB_NATIVE_TRANSPORT prepared FS-only=1 connected=0 map=Device; enter stock publication\n");
    rc=ahv_usb_native_controller_start(print,&transport,serial,0xc0,50);
    if(rc)return failed_start(rc);
    started=1;
    print("AHV_USB_NATIVE_TRANSPORT stock family started; descriptor/cable admission deferred; cadence=parent\n");
    return finish(0);
}
static int poll_action(void *context)
{
    (void)context;++report.polls;
    int rc=access_ready();if(rc)goto fault;
    rc=sample_cable();if(rc)goto fault;
    if(!cable_present) {
        if(cable_notified) {rc=cable_event(0,0);if(rc)goto fault;}
        rc=ahv_musb_pio_poll(&pio);return rc?rc:AHV_USB_NOT_READY;
    }
    rc=ahv_usb_phy_native_verify();report.phy_error=rc;
    if(rc) {cable_valid=0;goto fault;}
    rc=ahv_usb_native_controller_poll();
    if(rc && rc!=AHV_USB_NOT_READY)goto fault;
    const AhvUsbPublicationReport *p=ahv_usb_native_controller_report();
    if(p->descriptors_ready && !p->pending_functions && !cable_notified) {
        rc=cable_event(0,1);if(rc)goto fault;
    }
    if(!p->descriptors_ready || p->pending_functions)return AHV_USB_NOT_READY;
    rc=ahv_musb_pio_poll(&pio);
    if(rc)goto fault;
    return pio.connected?0:AHV_USB_NOT_READY;
fault:
    if(!report.error)report.error=rc;
    /* A hardware/sensor error closes the actual controller admission, without
     * fabricating a cable-absent bus event or reporting unsupported flushes. */
    report.cleanup_error=stop_action(0);
    return rc;
}
int ahv_usb_native_transport_poll(void)
{
    int rc=begin();if(rc)return rc;
    if(!started || stopping)return finish(AHV_USB_NOT_READY);
    rc=ahv_usb_native_controller_serialized(poll_action,0);return finish(rc);
}
int ahv_usb_native_transport_cleanup(void)
{
    int rc=begin();if(rc)return rc;
    rc=cleanup_inner();report.cleanup_error=rc;return finish(rc);
}
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void)
{return &report;}
