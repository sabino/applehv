/* SPDX-License-Identifier: MIT */
/* Original, synthetic stock-client interposition plus the real native parent,
 * PIO, controller and transfers. No Apple/silicon/host enumeration claim. */
#define AHV_USB_PARENT_FIXTURE_MAIN retained_parent_fixture_main
#define ahv_usb_native_controller_start old_start
#define ahv_usb_native_controller_poll old_poll
#define ahv_usb_native_controller_cable old_cable
#define ahv_usb_native_controller_stop old_stop
#define ahv_usb_native_controller_report old_report
#include "usb_native_transport_test.c"
#undef main
#undef ahv_usb_native_controller_start
#undef ahv_usb_native_controller_poll
#undef ahv_usb_native_controller_cable
#undef ahv_usb_native_controller_stop
#undef ahv_usb_native_controller_report
#include "lockdown_connect_gate.h"

static uint64_t ticks=100;
static uint32_t frequency=24000000,listener;
static unsigned family_off,family_on,nested_on_held,drain_callbacks;
static int recycle_failure,uncompleted_drain;
static Request queued,callback_request;
static char dump[1024];
uint64_t ahv_usb_transport_test_counter(void){return ticks;}
uint32_t ahv_usb_transport_test_frequency(void){return frequency;}
uint32_t ahv_usb_transport_test_listener(void){return listener;}
static void report_logger(const char *format,...)
{
    va_list args;va_start(args,format);vsnprintf(dump,sizeof(dump),format,args);va_end(args);
}
static void cancelled(void *context,void *request,int status,uint32_t bytes)
{
    complete(context,request,status,bytes);
    if(status==AHV_USB_CANCELLED) {
        ++drain_callbacks;
        assert(!(hw.common[0x40]&0x40));
        assert(!hw.controller.connected);
        assert(ahv_usb_controller_submit(&hw.controller,0x83,&callback_request,1,0,0)==AHV_USB_NOT_READY);
    }
}
static void update(void)
{
    publication.planned=hw.controller.planned;
    publication.descriptors_ready=hw.controller.descriptors_ready;
    publication.connected=hw.controller.connected;
    publication.configured=hw.controller.configuration;
    publication.transport_error=hw.controller.error;
}
int ahv_usb_native_controller_start(AhvUsbPrint p,const AhvUsbTransport *t,
    const char *s,uint8_t a,uint8_t m)
{
    int rc=old_start(p,t,s,a,m);if(rc)return rc;
    AhvUsbMemory memory={&hw,length,prepare,memory_read,memory_write,cancelled};
    return ahv_usb_controller_init(&hw.controller,&memory,&actual);
}
int ahv_usb_native_controller_poll(void)
{
    assert(gate_depth && !irq_depth);++stock_polls;
    if(!admit)return AHV_USB_NOT_READY;
    if(!hw.controller.planned) {
        const AhvUsbPipePlan plan[5]={{0,2,0,64},{1,2,0,64},{1,3,64,64},{0,2,0,64},{1,2,0,64}};
        uint8_t ids[5];assert(!ahv_usb_controller_plan(&hw.controller,plan,5,ids,5));
        publication.pending_functions=0;
        int rc=ahv_usb_controller_descriptors(&hw.controller,1);update();return rc;
    }
    int rc=ahv_usb_controller_reconcile(&hw.controller);update();return rc;
}
int ahv_usb_native_controller_cable(int present)
{
    assert(gate_depth && !irq_depth && (present==0 || present==1));
    if(present) {assert(cable_truth==1 && !cable_error);++cable_on;}else ++cable_off;
    /* The real stock FAMILY entry is void; its connect hook maps NOT_READY.
     * This interposition reproduces only that owned lifecycle boundary. */
    int rc=ahv_usb_controller_connect(&hw.controller,present);update();
    return rc==AHV_USB_NOT_READY?0:rc;
}
int ahv_usb_native_controller_stop(void)
{
    assert(gate_depth && !irq_depth);++stock_stops;
    int rc=ahv_usb_controller_stop(&hw.controller,AHV_USB_CANCELLED);update();return rc;
}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void)
{update();return &publication;}
int ahv_usb_native_controller_lockdown_recycle(int on)
{
    assert(gate_depth && !irq_depth);
    if(on) {
        ++family_on;assert(!hw.controller.connected && !(hw.common[0x40]&0x40));
        int rc=ahv_usb_controller_connect(&hw.controller,1);
        assert(rc==AHV_USB_NOT_READY && !hw.controller.connected);++nested_on_held;
        return recycle_failure?recycle_failure:0;
    }
    ++family_off;
    int rc=ahv_usb_controller_connect(&hw.controller,0);
    if(rc && rc!=AHV_USB_NOT_READY)return rc;
    if(recycle_failure)return recycle_failure;
    if(uncompleted_drain)return 0; /* Actual PIO/queue guard must reject this. */
    for(unsigned i=0;i<5;++i) {
        uint8_t ep=hw.controller.endpoint_ids[i];
        unsigned slot=(ep&15u)+((ep&0x80u)?6:0);
        if(hw.controller.transfers.endpoints[slot].active) {
            rc=ahv_usb_controller_deactivate(&hw.controller,ep);if(rc)return rc;
        }
    }
    for(unsigned i=0;i<12;++i) {
        uint8_t ep=(uint8_t)((i%6)|(i>=6?0x80:0));
        rc=ahv_usb_controller_abort(&hw.controller,ep,AHV_USB_CANCELLED);if(rc)return rc;
    }
    assert(!ahv_usb_pending(&hw.controller.transfers));
    hw.controller.configuration=0;return 0;
}
static void held(void)
{
    initialize_parent();assert(!start_parent());admit=1;
    assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);
    assert(!hw.controller.connected && !hw.controller.error && parent()->cable_notified);
    assert(cable_on==1 && cable_off==0 && parent()->cable_present);
}
static void attached(void)
{
    held();ticks+=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS;
    assert(!ahv_usb_native_transport_poll());
    assert(hw.controller.connected && !hw.controller.error && !listener);
}
static void configure(void)
{
    assert(!ahv_usb_controller_configuration(&hw.controller,1));
    assert(!ahv_usb_controller_activate(&hw.controller,0x83,2,64,0));
    queued=(Request){.length=17};callback_request=(Request){.length=1};
    assert(!ahv_usb_controller_submit(&hw.controller,0x83,&queued,17,0,0));
    assert(ahv_usb_pending(&hw.controller.transfers)==1);
}
int main(int argc,char **argv)
{
    assert(argc==2);const char *name=argv[1];
    if(!strcmp(name,"bad-frequency")) {
        initialize_parent();frequency=100;assert(start_parent()==AHV_USB_ARGUMENT);
        assert(!publication.owned && !parent()->connected);
    } else if(!strcmp(name,"held")) {
        held();for(unsigned i=0;i<12;++i) {ticks+=24000;assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);}
        assert(!parent()->error && !hw.controller.error && !hw.controller.stopped);
        assert(stock_polls==13 && !family_off && !family_on);
        assert(ahv_usb_native_transport_cleanup()==AHV_USB_BUSY);
        ahv_usb_native_lockdown_connect_dump(report_logger);
        assert(strstr(dump,"phase=4") && strstr(dump,"listener=0") && strstr(dump,"cancel=0"));
    } else if(!strcmp(name,"first-listener")) {
        held();listener=1;ticks+=24000;assert(!ahv_usb_native_transport_poll());
        assert(parent()->connected && !family_off && !family_on && !hw.controller.error);
        for(unsigned i=0;i<5;++i)assert(!ahv_usb_native_transport_poll());
        assert(!family_off && !family_on && cable_on==1);
    } else if(!strcmp(name,"fallback")) {
        held();ticks+=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS-1;
        assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY);
        ++ticks;assert(!ahv_usb_native_transport_poll() && parent()->connected);
        ahv_usb_native_lockdown_connect_dump(report_logger);
        assert(strstr(dump,"listener=0 timeout=1") && strstr(dump,"ons=1 offs=0"));
    } else if(!strcmp(name,"recycle") || !strcmp(name,"drain-failure") ||
              !strcmp(name,"drain-lied") || !strcmp(name,"on-failure")) {
        attached();configure();listener=1;ticks+=24000;
        if(!strcmp(name,"drain-failure"))hw.fail_flush=1;
        if(!strcmp(name,"drain-lied"))uncompleted_drain=1;
        int rc=ahv_usb_native_transport_poll();
        if(strcmp(name,"recycle") && strcmp(name,"on-failure")) {
            assert(rc==AHV_USB_IO || rc==AHV_USB_BUSY);
            assert(parent()->error && !parent()->connected && family_off==1 && !family_on);
            assert(parent()->clock_claim && parent()->phy_claim && !clock_cleanups && !phy_cleanups);
        } else {
            assert(rc==AHV_USB_NOT_READY && family_off==1 && !family_on);
            assert(queued.completed==1 && queued.status==AHV_USB_CANCELLED && drain_callbacks==1);
            assert(!hw.controller.stopped && !hw.controller.transfers.stopping && hw.controller.connect_requested);
            assert(!ahv_usb_pending(&hw.controller.transfers));
            ticks+=AHV_LOCKDOWN_CONNECT_SETTLE_TICKS-1;
            assert(ahv_usb_native_transport_poll()==AHV_USB_NOT_READY && !family_on);
            ++ticks;if(!strcmp(name,"on-failure"))recycle_failure=AHV_USB_IO;
            rc=ahv_usb_native_transport_poll();
            assert(family_on==1 && nested_on_held==1 && family_off==1);
            if(recycle_failure)assert(rc==AHV_USB_IO && !parent()->connected && parent()->error);
            else {
                assert(!rc && parent()->connected && !hw.controller.error);
                assert(!hw.controller.stopped && !hw.controller.transfers.stopping);
                configure(); /* A fresh configuration works; no permanent stop. */
                for(unsigned i=0;i<5;++i)assert(!ahv_usb_native_transport_poll());
                assert(family_off==1 && family_on==1 && !cable_off && cable_on==1);
            }
        }
    } else if(!strcmp(name,"write-failure") || !strcmp(name,"readback-failure")) {
        held();listener=1;
        if(!strcmp(name,"write-failure"))hw.fail_power_write=1;else hw.fail_power_readback=1;
        assert(ahv_usb_native_transport_poll()==AHV_USB_IO);
        assert(parent()->connection_uncertain && parent()->error && hw.controller.error);
        assert(parent()->clock_claim && parent()->phy_claim && !clock_cleanups && !phy_cleanups);
    } else if(!strcmp(name,"clock-backwards") || !strcmp(name,"invalid-listener")) {
        held();if(!strcmp(name,"clock-backwards"))ticks=99;else listener=2;
        int rc=ahv_usb_native_transport_poll();assert(rc==AHV_USB_IO || rc==AHV_USB_ARGUMENT);
        assert(parent()->error && hw.controller.error && !parent()->connected);
    } else if(!strcmp(name,"cable-absence") || !strcmp(name,"unknown-cable")) {
        held();listener=1;assert(!ahv_usb_native_transport_poll());
        if(!strcmp(name,"cable-absence"))cable_truth=0;else cable_error=AHV_USB_IO;
        int rc=ahv_usb_native_transport_poll();
        assert(rc==AHV_USB_NOT_READY || rc==AHV_USB_IO);
        assert(!parent()->connected);
        if(cable_error)assert(!cable_off && !parent()->cable_valid && parent()->cable_present);
        else assert(cable_off==1 && parent()->cable_valid && !parent()->cable_present);
    } else assert(!"unknown scenario");
    assert(!irq_depth && !gate_depth);puts("SYNTHETIC_USB_LOCKDOWN_INTEGRATION_PASS");return 0;
}
