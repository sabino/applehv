/* SPDX-License-Identifier: MIT */
/* Original RAM/gate/logger fixture; no real transport or Apple execution. */
#include "native_transport.h"
#include "native_publication.h"
#include "native_timer.h"
#include "musb_pio.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
int ahv_hardware_trial_run(AhvUsbPrint,AhvUsbMapIO,AhvUsbMapDevice,AhvUsbPhyCableRead);
int ahv_usb_transport_trial_poll(void);
int ahv_hardware_trial_cleanup(void);
static AhvMusbEp0Trace trace={.abi_version=1,.bytes=sizeof(trace),.capacity=AHV_EP0_TRACE_CAPACITY,
    .count=2,.attempted=2,.events={{.sequence=1},{.sequence=2}}};
static AhvMusbEp0TraceTail tail={.abi_version=1,.bytes=sizeof(tail),.capacity=AHV_EP0_TRACE_TAIL_CAPACITY,
    .count=2,.next=2,.events={{.sequence=1},{.sequence=2}}};
static AhvMusbPacketTrace packets={.abi_version=1,.bytes=sizeof(packets),.capacity=AHV_MUSB_PACKET_TRACE_CAPACITY};
static unsigned packet_snapshots,packet_begins,packet_rows,packet_ends,expected_packets,expected_packet_overflow;
static const unsigned packet_lengths[8]={17,20,28,36,64,1,17,64};
static unsigned tail_snapshots,phase,error_begins,error_rows,error_ends,tail_begins,tail_rows,tail_ends;
static unsigned expected_rows=2,expected_tail=2,expected_first=1,expected_last=2,expected_gap;
static unsigned expected_error,expected_error_sequence,expected_in_head;
static AhvUsbNativeTransportReport transport;
static AhvUsbNativeTimerReport timer;
static AhvUsbPublicationReport publication;
static AhvUsbPhyNativeReport phy;
static uint64_t ticks;
static unsigned gate,freezes,begins,rows,ends,unavailable,fail_gate;
static unsigned startups,poll_logs,timer_logs,fault_logs,snapshot_faults,cleanup_calls;
static unsigned head_limits,tail_limits,output_bytes;
static unsigned diagnostic_polls,diagnostic_prepares,diagnostic_snapshots;
#ifndef AHV_USB_TRIAL_ACTIVE_SECONDS
#define AHV_USB_TRIAL_ACTIVE_SECONDS 80
#endif
#if defined(AHV_USB_TRIAL_QUIET) && AHV_USB_TRIAL_QUIET == 1
enum { quiet=1 };
#else
enum { quiet=0 };
#endif
uint64_t ahv_usb_transport_trial_test_counter(void){return ticks;}
uint32_t ahv_usb_transport_trial_test_frequency(void){return 24000000;}
static void logger(const char *format,...)
{
    assert(!gate);
    va_list bytes;va_start(bytes,format);
    int length=vsnprintf(0,0,format,bytes);va_end(bytes);
    assert(length>=0);output_bytes+=(unsigned)length;
    if(strstr(format,"AHV_USB_EP0_TRACE_BEGIN")) {
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
        assert(diagnostic_prepares==1 && diagnostic_snapshots==1);
#endif
        assert(cleanup_calls==1 && phase==0);phase=1;++begins;
    }
    else if(strstr(format,"AHV_USB_EP0_TRACE_LIMIT")) {
        assert(phase==1 && !head_limits++);
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==trace.count);
        assert(va_arg(ap,unsigned)==expected_rows);assert(va_arg(ap,unsigned)==trace.count-expected_rows);
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
        assert(va_arg(ap,unsigned)==AHV_USB_TRIAL_TRACE_HEAD_LIMIT);
#else
        assert(0);
#endif
        assert(va_arg(ap,unsigned)==(trace.count!=expected_rows));va_end(ap);
    }
    else if(strstr(format,"AHV_USB_EP0_TRACE_END")) {
        assert(phase==1 && rows==expected_rows);phase=2;++ends;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==expected_rows);
        assert(va_arg(ap,unsigned)==trace.overflow);
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
        assert(va_arg(ap,unsigned)==trace.count);assert(va_arg(ap,unsigned)==trace.count-expected_rows);
        assert(va_arg(ap,unsigned)==(trace.count!=expected_rows));
#endif
        va_end(ap);
    }
    else if(strstr(format,"AHV_USB_EP0_TRACE_UNAVAILABLE")) {assert(cleanup_calls==1 && !phase);++unavailable;}
    else if(strstr(format,"AHV_USB_EP0_TRACE seq=")) {
        assert(phase==1);va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==++rows);va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_FIRST_ERROR_BEGIN")) {
        assert(phase==2);phase=3;++error_begins;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==expected_error);
        assert(va_arg(ap,unsigned)==expected_in_head);va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_FIRST_ERROR seq=")) {
        assert(phase==3 && expected_error && !error_rows);++error_rows;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==expected_error_sequence);va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_FIRST_ERROR_END")) {
        assert(phase==3 && error_rows==expected_error);phase=4;++error_ends;
    } else if(strstr(format,"AHV_USB_EP0_TAIL_LIMIT")) {
        assert(phase==4 && !tail_limits++);
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==tail.count);
        assert(va_arg(ap,unsigned)==expected_tail);assert(va_arg(ap,unsigned)==tail.count-expected_tail);
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
        assert(va_arg(ap,unsigned)==AHV_USB_TRIAL_TRACE_TAIL_LIMIT);
#else
        assert(0);
#endif
        assert(va_arg(ap,unsigned)==(tail.count!=expected_tail));va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_TAIL_BEGIN")) {
        assert(phase==4);phase=5;++tail_begins;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==1);
        assert(va_arg(ap,unsigned)==5224);assert(va_arg(ap,unsigned)==80);
        assert(va_arg(ap,unsigned)==64);assert(va_arg(ap,unsigned)==expected_tail);
        assert(va_arg(ap,unsigned)==expected_first);assert(va_arg(ap,unsigned)==expected_last);
        assert(va_arg(ap,unsigned)==expected_gap);va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_TAIL seq=")) {
        assert(phase==5);va_list ap;va_start(ap,format);
        assert(va_arg(ap,unsigned)==expected_first+tail_rows++);va_end(ap);
    } else if(strstr(format,"AHV_USB_EP0_TAIL_END")) {
        assert(phase==5 && tail_rows==expected_tail);phase=6;++tail_ends;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==expected_tail);
        assert(va_arg(ap,unsigned)==expected_first);assert(va_arg(ap,unsigned)==expected_last);
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
        assert(va_arg(ap,unsigned)==tail.count);assert(va_arg(ap,unsigned)==tail.count-expected_tail);
        assert(va_arg(ap,unsigned)==(tail.count!=expected_tail));
#endif
        va_end(ap);
    } else if(strstr(format,"AHV_USB_MUX_PACKET_BEGIN")) {
        assert(phase==6 && cleanup_calls==1);phase=7;++packet_begins;
        va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==1);
        assert(va_arg(ap,unsigned)==792);assert(va_arg(ap,unsigned)==96);
        assert(va_arg(ap,unsigned)==8);assert(va_arg(ap,unsigned)==expected_packets);
        assert(va_arg(ap,unsigned)==expected_packets+expected_packet_overflow);
        assert(va_arg(ap,unsigned)==expected_packet_overflow);va_end(ap);
    } else if(strstr(format,"AHV_USB_MUX_PACKET seq=")) {
        assert(phase==7 && packet_rows<expected_packets);
        unsigned i=packet_rows++;va_list ap;va_start(ap,format);
        assert(va_arg(ap,unsigned)==100u+10u*i);assert(!va_arg(ap,unsigned));
        assert(va_arg(ap,unsigned)==0x1234u+i);assert(va_arg(ap,unsigned)==7u+i);
        assert(va_arg(ap,unsigned)==(i&1u?0x83u:2u));assert(va_arg(ap,unsigned)==(i&1u));
        assert(va_arg(ap,unsigned)==10u+i);assert(va_arg(ap,unsigned)==20u+i);
        unsigned length=packet_lengths[i];assert(va_arg(ap,unsigned)==length);
        const char *data=va_arg(ap,const char *);assert(strstr(format,"data=%s") && strlen(data)==2u*length);
        const char digits[]="0123456789abcdef";
        for(unsigned n=0;n<length;++n) {
            unsigned byte=40u+20u*i+n;
            assert(data[2u*n]==digits[byte>>4] && data[2u*n+1u]==digits[byte&15u]);
        }
        va_end(ap);
    } else if(strstr(format,"AHV_USB_MUX_PACKET_END")) {
        assert(phase==7 && packet_rows==expected_packets);phase=8;++packet_ends;
    }
    else if(strstr(format,"AHV_USB_TRANSPORT_TRIAL_POLL ")) {++poll_logs;assert(!quiet);}
    else if(strstr(format,"AHV_USB_TRANSPORT_TRIAL_TIMER callbacks=")) {
        ++timer_logs;
        if(quiet) {
            /* Final cadence comes from the gated pre-cleanup snapshot. */
            assert(cleanup_calls==1 && timer.stopping && !timer.attached && !timer.armed);
            va_list ap;va_start(ap,format);assert(va_arg(ap,unsigned)==321);va_end(ap);
        }
    } else if(strstr(format,"AHV_USB_TRANSPORT_TRIAL_TIMER_SNAPSHOT_FAULT")) {
        ++snapshot_faults;assert(quiet && cleanup_calls==1);
    } else if(strstr(format,"AHV_USB_TRANSPORT_TRIAL_TIMER_FAULT")) {
        ++fault_logs;assert(cleanup_calls==1);
    } else if(strstr(format,"AHV_USB_TRANSPORT_TRIAL_START ") ||
              strstr(format,"AHV_USB_TRANSPORT_TRIAL_PHY ") ||
              strstr(format,"AHV_USB_TRANSPORT_TRIAL_TIMER_START "))++startups;
}
static uintptr_t map(uintptr_t a,uint32_t n){(void)n;return a;}
static uintptr_t device(uintptr_t a,uintptr_t b,uintptr_t c,uint32_t d)
{(void)b;(void)c;(void)d;return a;}
static int cable(uint8_t *out){*out=1;return 0;}
void ahv_test_diagnostic_poll(void)
{assert(!gate);++diagnostic_polls;}
void ahv_test_diagnostic_prepare(void)
{
    assert(!gate && !phase && !diagnostic_prepares && !diagnostic_snapshots);
    assert(fail_gate?!freezes:(freezes==1 && trace.frozen && packet_snapshots==1));
    ++diagnostic_prepares;
}
void ahv_test_diagnostic_snapshot(AhvUsbPrint p)
{
    assert(!gate && !phase && diagnostic_prepares==1 && !diagnostic_snapshots);
    assert(p==logger);++diagnostic_snapshots;p("SYNTHETIC_KERNEL_SNAPSHOT\n");
}
int ahv_usb_native_controller_serialized(int (*action)(void *),void *context)
{
    assert(!gate);
    if(fail_gate)return AHV_USB_NOT_READY;
    gate=1;int rc=action(context);gate=0;return rc;
}
const AhvMusbEp0Trace *ahv_musb_pio_ep0_trace_freeze(void)
{assert(gate && !diagnostic_prepares && !diagnostic_snapshots);++freezes;trace.frozen=1;return &trace;}
const AhvMusbEp0TraceTail *ahv_musb_pio_ep0_trace_tail(void)
{assert(gate && trace.frozen && freezes==1);++tail_snapshots;return &tail;}
const AhvMusbPacketTrace *ahv_musb_pio_packet_trace(void)
{assert(gate && trace.frozen && freezes==1 && tail_snapshots==1);++packet_snapshots;return &packets;}
int ahv_usb_native_transport_start(AhvUsbPrint p,AhvUsbMapIO m,AhvUsbMapDevice d,
                                 AhvUsbPhyCableRead c,const char *serial)
{assert(p==logger && m==map && d==device && c==cable && strlen(serial)==40);transport.started=1;return 0;}
int ahv_usb_native_transport_cleanup(void){assert(timer.stopping && !timer.armed && !timer.attached);++cleanup_calls;transport.stopping=1;return AHV_USB_BUSY;}
const AhvUsbNativeTransportReport *ahv_usb_native_transport_report(void){return &transport;}
const AhvUsbPublicationReport *ahv_usb_native_controller_report(void){return &publication;}
const AhvUsbPhyNativeReport *ahv_usb_phy_native_report(void){return &phy;}
int ahv_usb_native_timer_start(AhvUsbPrint p,const char *build,const char *hash)
{
    assert(p==logger && !strcmp(build,"7E18") && !strcmp(hash,AHV_USB_TIMER_KERNEL_SHA256));
    timer=(AhvUsbNativeTimerReport){.guards_valid=1,.owned=1,.attached=1,.armed=1,
        .owner_retained=1,.loop_retained=1,.requested_interval_ms=1};return 0;
}
int ahv_usb_native_timer_cleanup(void){timer.stopping=1;timer.armed=timer.attached=0;timer.callbacks=UINT32_MAX;return AHV_USB_BUSY;}
const AhvUsbNativeTimerReport *ahv_usb_native_timer_report(void){return &timer;}
int main(int argc,char **argv)
{
    assert(argc==2);
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY && diagnostic_polls==1);
#endif
    if(!strcmp(argv[1],"packets") || !strcmp(argv[1],"packet-overflow") || !strcmp(argv[1],"bounded")) {
        expected_packets=!strcmp(argv[1],"packets")?2:8;
        expected_packet_overflow=expected_packets==8?4:0;
        packets.count=expected_packets;packets.attempted=expected_packets+expected_packet_overflow;
        packets.overflow=expected_packet_overflow;
        for(unsigned i=0;i<expected_packets;++i) {
            packets.events[i]=(AhvMusbPacketTraceEvent){.ticks=0x1234u+i,.sequence=100u+10u*i,
                .poll=7u+i,.control_generation=10u+i,.endpoint_generation=20u+i,
                .length=(uint16_t)packet_lengths[i],.endpoint=(uint8_t)(i&1u?0x83:2),.direction=(uint8_t)(i&1u)};
            for(unsigned n=0;n<packet_lengths[i];++n)packets.events[i].data[n]=(uint8_t)(40u+20u*i+n);
        }
    } else if(!strcmp(argv[1],"packet-invalid"))packets.attempted=1;
    else if(!strcmp(argv[1],"packet-zero") || !strcmp(argv[1],"packet-large")) {
        packets.count=packets.attempted=1;
        packets.events[0].length=(uint16_t)(!strcmp(argv[1],"packet-zero")?0:65);
    }
    if(!strcmp(argv[1],"overflow") || !strcmp(argv[1],"bounded")) {
        trace.count=512;trace.attempted=900;trace.overflow=388;
        for(unsigned i=0;i<trace.count;++i)trace.events[i].sequence=i+1u;
        tail.count=64;tail.next=5;tail.first_error_valid=1;
        tail.first_error=(AhvMusbEp0TraceEvent){.sequence=650,.kind=AHV_EP0_TRACE_FIRST_ERROR,.result=AHV_USB_IO};
        for(unsigned i=0;i<64;++i)tail.events[(tail.next+i)%64].sequence=837u+i;
        expected_rows=512;expected_tail=64;expected_first=837;expected_last=900;expected_gap=324;
        expected_error=1;expected_error_sequence=650;
    } else if(!strcmp(argv[1],"early-error")) {
        trace.events[1].kind=AHV_EP0_TRACE_FIRST_ERROR;tail.events[1]=trace.events[1];
        tail.first_error_valid=1;tail.first_error=trace.events[1];
        expected_error=expected_in_head=1;expected_error_sequence=2;
    }
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
    if(expected_rows>AHV_USB_TRIAL_TRACE_HEAD_LIMIT)expected_rows=AHV_USB_TRIAL_TRACE_HEAD_LIMIT;
#endif
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
    if(expected_tail>AHV_USB_TRIAL_TRACE_TAIL_LIMIT) {
        unsigned omitted=expected_tail-AHV_USB_TRIAL_TRACE_TAIL_LIMIT;
        expected_tail=AHV_USB_TRIAL_TRACE_TAIL_LIMIT;expected_first+=omitted;
        expected_gap=expected_first>trace.count+1u?expected_first-trace.count-1u:0;
    }
#endif
    assert(!ahv_hardware_trial_run(logger,map,device,cable));
    assert(startups==3);
    if(!strcmp(argv[1],"activity")) {
        for(unsigned n=0;n<501;++n) {
            if(n==1)++transport.setups;
            if(n==2)++transport.resets;
            if(n==3)transport.connected=1;
            assert(!ahv_usb_transport_trial_poll());
        }
        assert(!freezes && !tail_snapshots && !packet_snapshots && !begins && !rows && !ends && !cleanup_calls && !phase);
        assert(quiet?(!poll_logs && !timer_logs):(poll_logs==6 && timer_logs==2));
    }
    timer.callbacks=321;timer.polls=123;timer.interval_samples=320;
    if(!strcmp(argv[1],"cutoff") || !strcmp(argv[1],"activity") || !strcmp(argv[1],"cutoff-gate-failure"))ticks=UINT64_C(24000000)*AHV_USB_TRIAL_ACTIVE_SECONDS;
    else {timer.error=AHV_USB_IO;timer.stopping=1;}
    fail_gate=!strcmp(argv[1],"gate-failure") || !strcmp(argv[1],"cutoff-gate-failure");
    assert(ahv_usb_transport_trial_poll());
    assert(cleanup_calls==1);
    if(quiet)assert(!poll_logs && (fail_gate?(snapshot_faults==1 && !timer_logs):(timer_logs==1 && !snapshot_faults)));
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    unsigned prior_polls=diagnostic_polls;
#endif
    assert(ahv_usb_transport_trial_poll()==AHV_USB_NOT_READY);
#ifdef AHV_TEST_DIAGNOSTIC_GLUE
    assert(diagnostic_polls==prior_polls+1 && diagnostic_prepares==1 && diagnostic_snapshots==1);
#else
    assert(!diagnostic_polls && !diagnostic_prepares && !diagnostic_snapshots);
#endif
    assert(ahv_hardware_trial_cleanup()==AHV_USB_BUSY);
    if(fail_gate)assert(!freezes && !tail_snapshots && !packet_snapshots && !begins && !rows && !ends && unavailable==1 && !phase);
    else if(!strcmp(argv[1],"packet-invalid") || !strcmp(argv[1],"packet-zero") ||
            !strcmp(argv[1],"packet-large"))assert(freezes==1 && tail_snapshots==1 &&
        packet_snapshots==1 && unavailable==1 && !begins && !phase);
    else assert(freezes==1 && tail_snapshots==1 && begins==1 && rows==expected_rows && ends==1 &&
        !unavailable && trace.frozen && phase==8 && error_begins==1 && error_rows==expected_error &&
        error_ends==1 && tail_begins==1 && tail_rows==expected_tail && tail_ends==1 &&
        packet_snapshots==1 && packet_begins==1 && packet_rows==expected_packets && packet_ends==1);
    if(phase==8) {
#ifdef AHV_USB_TRIAL_TRACE_HEAD_LIMIT
        assert(head_limits==1);
#else
        assert(!head_limits);
#endif
#ifdef AHV_USB_TRIAL_TRACE_TAIL_LIMIT
        assert(tail_limits==1);
#else
        assert(!tail_limits);
#endif
    }
    if(!strcmp(argv[1],"bounded")) {
        assert(trace.count==512 && trace.attempted==900 && trace.overflow==388);
        assert(tail.count==64 && tail.next==5 && tail.first_error.sequence==650);
        assert(trace.events[511].sequence==512 && tail.events[4].sequence==900);
        assert(packet_rows==8 && error_rows==1);
#if defined(AHV_USB_TRIAL_TRACE_HEAD_LIMIT) && defined(AHV_USB_TRIAL_TRACE_TAIL_LIMIT)
        assert(rows==32 && tail_rows==16 && expected_first==885 && expected_last==900);
        assert(output_bytes<=18000);
        printf("SYNTHETIC_USB_EP0_BOUNDED bytes=%u head=%u tail=%u first-error=%u packets=%u\n",
            output_bytes,rows,tail_rows,error_rows,packet_rows);
#endif
    }
    puts("SYNTHETIC_USB_EP0_TRACE_DUMP_PASS");return 0;
}
