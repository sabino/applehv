/* SPDX-License-Identifier: MIT */
/* Original parent/ownership fixture. The register model is the existing
 * original PIO fixture; stock publication and lease providers are interposed
 * to exercise the parent, not to claim Apple or silicon execution. */
#define main retained_packet_fixture_main
#include "usb_musb_pio_test.c"
#undef main
#include <stdarg.h>
#include "native_transport.h"
#include "clock_native.h"
#include "native_publication.h"

static Fixture hw;
static _Alignas(4096) uint8_t page[4096];
static AhvUsbPublicationReport publication;
static AhvUsbPhyNativeReport phy;
static AhvUsbTransport actual;
static AhvUsbPhyCableRead phy_cable;
static uint32_t psr=0x13;
static unsigned irq_depth,gate_depth,gate_calls,normal_checks;
static unsigned clock_owned,clock_cleanups,phy_cleanups,full_checks,hardware_checks;
static unsigned maps,devices,cable_reads,cable_on,cable_off,stock_polls,stock_stops;
static unsigned actual_setups,actual_events,actual_cancels,actual_clear_halts;
static unsigned barriers,admit,cleanup_sequence;
static int cable_truth=1,cable_error,map_mode,device_error,clock_error,phy_error;
static int phy_cleanup_error,publication_error,publication_failure_owned;
static uint32_t serial_command;
static unsigned serial_writes,serial_high;
static int serial_foreign,serial_no_pulse,serial_ambiguous,serial_revoked;
static const char serial[]="0123456789abcdef0123456789abcdef01234567";

uint32_t ahv_usb_transport_test_psr(void){++normal_checks;return psr;}
uint32_t ahv_usb_transport_test_lock(void)
{uint32_t before=psr;psr|=0x80; ++irq_depth;return before;}
void ahv_usb_transport_test_unlock(uint32_t before)
{assert(irq_depth);--irq_depth;psr=before;}
void ahv_usb_transport_test_barrier(void){++barriers;}
static uint16_t offset(uintptr_t address)
{assert(address>=(uintptr_t)page && address<(uintptr_t)page+4096);return (uint16_t)(address-(uintptr_t)page);}
int ahv_usb_transport_test_read(uintptr_t address,unsigned width,uint32_t *value)
{
    uint16_t reg=offset(address);assert(hw.lease);
    if(reg==0x410) {
        assert(irq_depth && (width==1 || width==4));
        *value=width==1?serial_command&255u:serial_command;return 0;
    }
    if(width==1){uint8_t v=0;int rc=read8(&hw,reg,&v);*value=v;return rc;}
    assert(width==2);uint16_t v=0;int rc=read16(&hw,reg,&v);*value=v;return rc;
}
int ahv_usb_transport_test_write(uintptr_t address,unsigned width,uint32_t value)
{
    uint16_t reg=offset(address);assert(hw.lease);
    if(reg==0x410) {
        assert(irq_depth && (width==1 || width==4));++serial_writes;
        if(serial_no_pulse && !serial_high){serial_no_pulse=0;return AHV_USB_IO;}
        serial_command=width==1?(serial_command&~255u)|(value&255u):value;
        if(value&1u){++serial_high;if(serial_ambiguous)return AHV_USB_IO;}
        return 0;
    }
    if(width==1)return write8(&hw,reg,(uint8_t)value);
    assert(width==2);return write16(&hw,reg,(uint16_t)value);
}
uint32_t ahv_usb_transport_test_fifo_read(uintptr_t address,void *buffer,uint32_t n)
{return read_fifo(&hw,offset(address),buffer,n);}
uint32_t ahv_usb_transport_test_fifo_write(uintptr_t address,const void *buffer,uint32_t n)
{return write_fifo(&hw,offset(address),buffer,n);}
static void logger(const char *format,...){assert(format);}
static uintptr_t map_io(uintptr_t physical,uint32_t bytes)
{
    ++maps;assert(!irq_depth && physical==0x01c19000 && bytes==4096);
    return map_mode==1?0:(uintptr_t)page+(map_mode==2?1:0);
}
static uintptr_t map_device(uintptr_t va,uintptr_t physical,uintptr_t end,uint32_t flags)
{
    ++devices;assert(!irq_depth && va==(uintptr_t)page && physical==0x01c19000);
    assert(end==0x01c1a000 && flags==3);
    return device_error?va:va+4096;
}
static int measure(uint8_t *present)
{
    ++cable_reads;assert(irq_depth && (psr&0x80));
    if(cable_error)return cable_error;
    *present=(uint8_t)cable_truth;return 0;
}
int ahv_usb_clock_native_acquire(AhvUsbMapIO map,AhvUsbMapDevice device)
{
    assert(map==map_io && device==map_device && !irq_depth);
    if(clock_error==AHV_USB_BUSY)return clock_error;
    clock_owned=1;hw.lease=1;return clock_error;
}
int ahv_usb_clock_native_verify(void)
{return clock_owned && hw.lease?0:AHV_USB_NOT_READY;}
int ahv_usb_clock_native_phy0_exclusive(void)
{assert(irq_depth);return serial_foreign || (serial_revoked && serial_high)?AHV_USB_BUSY:ahv_usb_clock_native_verify();}
int ahv_usb_clock_native_cleanup(void)
{
    ++clock_cleanups;assert(!publication.owned && !phy.owned && !phy.active && !phy.uncertain);
    assert(clock_owned);cleanup_sequence=cleanup_sequence*10+2;
    clock_owned=0;hw.lease=0;return 0;
}
int ahv_usb_phy_native_acquire(AhvUsbMapIO map,AhvUsbMapDevice device,AhvUsbPhyCableRead cable)
{
    assert(clock_owned && map==map_io && device==map_device && cable==measure);
    phy_cable=cable;
    if(phy_error==AHV_USB_BUSY)return phy_error;
    phy.owned=phy.active=1;phy.uncertain=(uint32_t)(phy_error!=0);return phy_error;
}
int ahv_usb_phy_native_verify_hardware(void)
{
    ++hardware_checks;
    return clock_owned && hw.lease && phy.owned && phy.active && !phy.uncertain?0:AHV_USB_NOT_READY;
}
int ahv_usb_phy_native_verify(void)
{
    ++full_checks;int rc=ahv_usb_phy_native_verify_hardware();if(rc)return rc;
    uint8_t present=0;uint32_t token=ahv_usb_transport_test_lock();
    rc=phy_cable(&present);ahv_usb_transport_test_unlock(token);
    if(rc)return rc;
    return present==1?0:AHV_USB_NOT_READY;
}
int ahv_usb_phy_native_cleanup(void)
{
    ++phy_cleanups;assert(!publication.owned && clock_owned);
    if(phy_cleanup_error)return phy_cleanup_error;
    cleanup_sequence=cleanup_sequence*10+1;phy.owned=phy.active=phy.uncertain=0;return 0;
}
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void){return &phy;}

int ahv_usb_native_controller_start(AhvUsbPrint print,const AhvUsbTransport *transport,
    const char *identity,uint8_t attributes,uint8_t max_power)
{
    assert(!irq_depth && !gate_depth && print==logger && !strcmp(identity,serial));
    assert(attributes==0xc0 && max_power==50 && !(hw.common[0x40]&0x40));
    assert(clock_owned && phy.owned && phy.active);actual=*transport;
    publication.owned=(uint32_t)(!publication_error || publication_failure_owned);
    if(publication_error)return publication_error;
    publication.started=publication.published=1;publication.pending_functions=1;return 0;
}
int ahv_usb_native_controller_serialized(int (*callback)(void *),void *context)
{
    assert(!irq_depth && !(psr&0x80));
    if(!publication.started)return AHV_USB_NOT_READY;
    ++gate_calls;++gate_depth;int rc=callback(context);--gate_depth;return rc;
}
int ahv_usb_native_controller_poll(void)
{
    assert(gate_depth && !irq_depth);++stock_polls;
    if(!admit)return AHV_USB_NOT_READY;
    publication.pending_functions=0;publication.planned=publication.descriptors_ready=1;return 0;
}
int ahv_usb_native_controller_cable(int present)
{
    assert(gate_depth && !irq_depth && (present==0 || present==1));
    if(present)assert(publication.descriptors_ready && !publication.pending_functions && cable_truth==1 && !cable_error);
    int rc=actual.connect(actual.context,present);
    if(!rc){publication.connected=(uint32_t)present;if(present)++cable_on;else ++cable_off;}
    return rc;
}
int ahv_usb_native_controller_stop(void)
{
    assert(gate_depth && !irq_depth);++stock_stops;
    int rc=actual.connect(actual.context,0);if(rc)return rc;
    publication.connected=0;
    for(unsigned i=0;i<6;++i) {
        rc=actual.flush(actual.context,(uint8_t)i);if(rc)return rc;
        rc=actual.flush(actual.context,(uint8_t)(i|0x80));if(rc)return rc;
    }
    return 0;
}
int ahv_usb_native_controller_next_in(uint8_t ep,void *buffer,uint32_t capacity,uint32_t *n)
{assert(gate_depth && ep>=0x80 && buffer && capacity==64 && n);*n=0;return AHV_USB_NOT_READY;}
int ahv_usb_native_controller_ack_in(uint8_t ep)
{(void)ep;assert(!"No IN request was accepted by this parent fixture");return AHV_USB_NOT_READY;}
int ahv_usb_native_controller_out(uint8_t ep,const void *buffer,uint32_t n)
{(void)ep;(void)buffer;(void)n;assert(!"No OUT request was accepted by this parent fixture");return AHV_USB_NOT_READY;}
int ahv_usb_native_controller_control(const void *buffer,int setup,uint32_t n)
{
    assert(gate_depth && !irq_depth && setup && n==8 && buffer);
    assert(actual_cancels==2 && actual_clear_halts==1);++actual_setups;return 0;
}
int ahv_usb_native_controller_cancel(uint8_t ep)
{assert(gate_depth && (ep==0 || ep==0x80));++actual_cancels;return actual.flush(actual.context,ep);}
int ahv_usb_native_controller_clear_control_halt(void)
{
    assert(gate_depth);++actual_clear_halts;
    int rc=actual.stall(actual.context,0,0);
    if(!rc)rc=actual.stall(actual.context,0x80,0);
    return rc;
}
int ahv_usb_native_controller_event(unsigned which)
{
    assert(gate_depth && !irq_depth && which==AHV_USB_EVENT_RESET);++actual_events;
    assert(hw.epbytes[0][0x18]==0);
    int rc=actual.stage_address(actual.context,0);
    if(!rc)rc=actual.apply_address(actual.context,0);
    return rc;
}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void){return &publication;}
static void initialize_parent(void)
{
    hw.common[0x40]=0x20;hw.common[0x41]=0x80;hw.index=5;hw.cable=1;
}
static int start_parent(void)
{return ahv_usb_native_transport_start(logger,map_io,map_device,measure,serial);}
static const AhvUsbNativeTransportReport *parent(void)
{return ahv_usb_native_transport_report();}
static void connect_parent(void)
{
    assert(!start_parent() && parent()->started && !parent()->connected);
    admit=1;assert(!ahv_usb_native_transport_poll());
    assert(parent()->connected && cable_on==1 && hw.common[0x40]==0x40);
    assert(!actual_events && !actual_setups && !parent()->in_acks);
}
static void retained_cleanup(void)
{
    assert(ahv_usb_native_transport_cleanup()==AHV_USB_BUSY);
    assert(parent()->publication_owned && parent()->clock_claim && parent()->phy_claim);
    assert(clock_owned && phy.owned && !clock_cleanups && !phy_cleanups);
}
#ifdef AHV_USB_PARENT_FIXTURE_MAIN
#define main AHV_USB_PARENT_FIXTURE_MAIN
#endif
int main(int argc,char **argv)
{
    assert(argc==2);initialize_parent();const char *scenario=argv[1];
    if(!strcmp(scenario,"mapping-null") || !strcmp(scenario,"mapping-unaligned") ||
       !strcmp(scenario,"mapping-device")) {
        if(!strcmp(scenario,"mapping-null"))map_mode=1;
        else if(!strcmp(scenario,"mapping-unaligned"))map_mode=2;
        else device_error=1;
        assert(start_parent()==AHV_USB_NOT_READY && !hw.mmio);
        assert(!parent()->clock_claim && !parent()->phy_claim && !parent()->mapped);
        assert(phy_cleanups==1 && clock_cleanups==1 && cleanup_sequence==12);
    } else if(!strcmp(scenario,"unknown-start") || !strcmp(scenario,"invalid-start") ||
              !strcmp(scenario,"absent-start")) {
        if(!strcmp(scenario,"unknown-start"))cable_error=AHV_USB_IO;
        else cable_truth=!strcmp(scenario,"invalid-start")?2:0;
        int expected=cable_error?cable_error:cable_truth?AHV_USB_ARGUMENT:AHV_USB_NOT_READY;
        assert(start_parent()==expected && !maps && !clock_owned && !phy.owned && !hw.mmio);
    } else if(!strcmp(scenario,"clock-partial")) {
        clock_error=AHV_USB_IO;assert(start_parent()==AHV_USB_IO);
        assert(clock_cleanups==1 && !clock_owned && !maps && !phy_cleanups);
    } else if(!strcmp(scenario,"clock-foreign")) {
        clock_error=AHV_USB_BUSY;assert(start_parent()==AHV_USB_BUSY);
        assert(!clock_cleanups && !parent()->clock_claim && !maps);
    } else if(!strcmp(scenario,"phy-partial")) {
        phy_error=phy_cleanup_error=AHV_USB_IO;
        assert(start_parent()==AHV_USB_IO && parent()->cleanup_error==AHV_USB_IO);
        assert(parent()->clock_claim && parent()->phy_claim && phy.uncertain && !clock_cleanups);
        phy_cleanup_error=0;assert(!ahv_usb_native_transport_cleanup());
        assert(cleanup_sequence==12 && !clock_owned && !parent()->phy_claim);
    } else if(!strcmp(scenario,"pending")) {
        assert(!start_parent());unsigned mmio=hw.mmio;
        assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);
        assert(gate_calls==1 && stock_polls==1 && !cable_on && !parent()->connected);
        assert(hw.mmio==mmio && !actual_events && !actual_setups);
        retained_cleanup();assert(!parent()->connected && !parent()->connection_uncertain);
    } else if(!strcmp(scenario,"reset-setup")) {
        connect_parent();hw.usb=4;assert(!ahv_usb_native_transport_poll());
        assert(actual_events==1 && parent()->resets==1 && !hw.usb && !parent()->in_acks);
        const uint8_t setup[8]={0x80,6,0,1,0,0,18,0};
        memcpy(hw.fifo[0],setup,8);hw.fifo_length[0]=8;hw.fifo_read[0]=0;
        hw.epwords[0][4]=8;hw.epwords[0][1]=1;hw.tx=1;
        assert(!ahv_usb_native_transport_poll());
        assert(actual_setups==1 && parent()->setups==1 && actual_cancels==2 && actual_clear_halts==1);
        assert(!parent()->in_acks && !parent()->out_packets && !hw.tx);
        retained_cleanup();
    } else if(!strcmp(scenario,"cable-fall")) {
        connect_parent();cable_truth=0;unsigned full_before=full_checks;
        assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);
        assert(cable_off==1 && full_checks==full_before && !parent()->connected);
        assert(parent()->cable_valid && !parent()->cable_present && !parent()->cable_notified);
        retained_cleanup();
    } else if(!strcmp(scenario,"unknown-connected")) {
        connect_parent();cable_error=AHV_USB_IO;
        assert(ahv_usb_native_transport_poll()==AHV_USB_IO);
        assert(!cable_off && !parent()->cable_valid && parent()->cable_present && parent()->cable_notified);
        assert(!parent()->connected && parent()->stopping && !parent()->cleanup_error);
        /* The first real stop has closed PIO. A later stock flush honestly
         * rejects that inactive transport; publication and leases stay held. */
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_NOT_READY);
        assert(parent()->publication_owned && parent()->clock_claim && parent()->phy_claim);
        assert(!clock_cleanups && !phy_cleanups);
    } else if(!strcmp(scenario,"clock-loss")) {
        connect_parent();hw.lease=0;unsigned before=hw.mmio;
        assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);
        assert(hw.mmio==before && parent()->connected && parent()->connection_uncertain);
        assert(parent()->cleanup_error==AHV_USB_NOT_READY && !cable_off);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_NOT_READY);
        assert(!clock_cleanups && !phy_cleanups && clock_owned && phy.owned);
    } else if(!strcmp(scenario,"power-write")) {
        connect_parent();hw.fail_power_write=1;cable_truth=0;
        assert(ahv_usb_native_transport_poll()==AHV_USB_IO);
        assert(parent()->connection_uncertain && !cable_off && parent()->clock_claim && parent()->phy_claim);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_IO && !clock_cleanups && !phy_cleanups);
    } else if(!strcmp(scenario,"publication-unowned")) {
        publication_error=AHV_USB_IO;assert(start_parent()==AHV_USB_IO);
        assert(!parent()->publication_owned && parent()->clock_claim && parent()->phy_claim);
        assert(parent()->serial_reset_required && parent()->serial_issued);
        assert(parent()->cleanup_error==AHV_USB_BUSY && !cleanup_sequence && clock_owned && phy.owned);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_BUSY && !clock_cleanups && !phy_cleanups);
    } else if(!strcmp(scenario,"serial-foreign") || !strcmp(scenario,"serial-no-pulse")) {
        serial_foreign=!strcmp(scenario,"serial-foreign");serial_no_pulse=!serial_foreign;
        assert(start_parent()==(serial_foreign?AHV_USB_BUSY:AHV_USB_IO));
        assert(!serial_high && !parent()->serial_reset_required);
        assert(!parent()->clock_claim && !parent()->phy_claim && cleanup_sequence==12);
        assert(serial_foreign?!serial_writes:serial_writes==2);
    } else if(!strcmp(scenario,"serial-ambiguous-pulse") || !strcmp(scenario,"serial-revoked")) {
        serial_ambiguous=!strcmp(scenario,"serial-ambiguous-pulse");serial_revoked=!serial_ambiguous;
        assert(start_parent()==(serial_ambiguous?AHV_USB_IO:AHV_USB_BUSY));
        assert(serial_high==1 && parent()->serial_reset_required && !parent()->serial_issued);
        assert(parent()->clock_claim && parent()->phy_claim && !cleanup_sequence);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_BUSY && !clock_cleanups && !phy_cleanups);
    } else if(!strcmp(scenario,"publication-owned")) {
        publication_error=AHV_USB_IO;publication_failure_owned=1;
        assert(start_parent()==AHV_USB_IO && parent()->publication_owned);
        assert(parent()->cleanup_error==AHV_USB_NOT_READY && parent()->clock_claim && parent()->phy_claim);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_NOT_READY && !clock_cleanups && !phy_cleanups);
    } else if(!strcmp(scenario,"irq-context")) {
        psr=0x93;assert(start_parent()==AHV_USB_NOT_READY && !maps && !cable_reads);
        psr=0x12;assert(start_parent()==AHV_USB_NOT_READY && !maps && !cable_reads);
        psr=0x13;
    } else if(!strcmp(scenario,"mmio-guards")) {
        assert(!start_parent());AhvMusbPio *p=actual.context;unsigned before=hw.mmio;
        assert(p->ops.write8(0,0x41,1)==AHV_USB_ARGUMENT); /* Host/session/VBUS. */
        assert(p->ops.write8(0,0x40,0x60)==AHV_USB_ARGUMENT); /* HS negotiation. */
        assert(p->ops.write16(0,0x86,0x2000)==AHV_USB_ARGUMENT); /* RX DMA. */
        assert(p->ops.write16(0,0x88,0)==AHV_USB_ARGUMENT); /* RXCOUNT is read-only. */
        assert(!p->ops.write8(0,0x42,1));
        assert(p->ops.write16(0,0x82,0x1000)==AHV_USB_ARGUMENT); /* TX DMA. */
        assert(p->ops.write16(0,0x82,0x100)==AHV_USB_ARGUMENT); /* CSR0-only flush. */
        assert(!p->ops.write8(0,0x42,0));
        assert(p->ops.write16(0,0x82,0x2000)==AHV_USB_ARGUMENT); /* TX-only mode. */
        assert(p->ops.write8(0,0xc0,0)==AHV_USB_ARGUMENT); /* PHYCTL. */
        assert(p->ops.read_fifo(0,24,page,1)==0 && p->ops.write_fifo(0,0,page,65)==0);
        assert(hw.mmio==before+5); /* Two INDEX writes and three CSR INDEX reads. */
        retained_cleanup();
    } else assert(!"Unknown fixture scenario");
    assert(!irq_depth && !gate_depth && psr==0x13);
    assert(parent()->barriers==barriers);
    puts("SYNTHETIC_USB_NATIVE_TRANSPORT_PASS");return 0;
}
