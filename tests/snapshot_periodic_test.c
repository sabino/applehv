/* SPDX-License-Identifier: MIT */
#include "snapshot_periodic.h"
/* Reuse only original synthetic API/reference fixtures, not kernel behavior. */
#define main snapshot_fixture_main
#include "native_snapshot_test.c"
#undef main
void ahv_log_calendar(AhvLogCalendar *out)
{
    *out=(AhvLogCalendar){.before_tick=fake_tick(),.after_tick=fake_tick(),
        .calendar={1791400000,12345},.valid=1};
}
static unsigned details,rows,thread_rows;
static void listener_cases(const AhvPeriodicSample *sample)
{
    AhvPeriodicSample base=*sample,r;
    base.process_count=1;base.socket_count=1;
    assert(ahv_periodic_sample_has_lockdown_listener(&base));
    assert(!ahv_periodic_sample_has_lockdown_listener(0));
#define REJECT(change) do { r=base; change; assert(!ahv_periodic_sample_has_lockdown_listener(&r)); } while(0)
    REJECT(r.process_overflow=1);
    REJECT(r.socket_overflow=1);
    REJECT(r.process_count=AHV_PERIODIC_PROCESS_CAPACITY+1);
    REJECT(r.socket_count=AHV_PERIODIC_SOCKET_CAPACITY+1);
    REJECT(r.interface_find_rc=1);
    REJECT(r.interface_list_rc=1);
    REJECT(r.interface_release_rc=1);
    REJECT(r.interface_flags&=~1u);
    REJECT(r.loopback_127001=0);
    REJECT(r.sockets[0].type_rc=1);
    REJECT(r.sockets[0].name_rc=1);
    REJECT(r.sockets[0].listen_rc=1);
    REJECT(r.sockets[0].drop_rc=1);
    REJECT(r.sockets[0].domain=1);
    REJECT(r.sockets[0].type=2);
    REJECT(r.sockets[0].protocol=17);
    REJECT(r.sockets[0].accepting=0);
    REJECT(r.sockets[0].option_bytes=2);
    REJECT(r.sockets[0].address[0]=7);
    REJECT(r.sockets[0].address[1]=1);
    REJECT(r.sockets[0].address[2]=0x7e;r.sockets[0].address[3]=0xf2);
    REJECT(r.sockets[0].address[4]=10);
    REJECT(r.processes[0].kind=2);
    REJECT(r.processes[0].pid=0);
    REJECT(r.processes[0].pid++);
    REJECT(r.processes[0].version++);
    REJECT(r.processes[0].exiting=1);
    REJECT(r.processes[0].errors=1);
    REJECT(r.processes[0].drop_errors=1);
#undef REJECT
    r=base;r.sockets[0].address[4]=127;r.sockets[0].address[7]=1;
    assert(ahv_periodic_sample_has_lockdown_listener(&r));
    r.sockets[0].address[7]=2;
    assert(!ahv_periodic_sample_has_lockdown_listener(&r));
}
static void periodic_logger(const char *format,...)
{
    char line[1400];va_list args;va_start(args,format);
    int bytes=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(bytes>0 && bytes<(int)sizeof(line));
    if(strstr(line,"AHV_USB_PERIODIC_SAMPLE "))++rows;
    if(strstr(line,"AHV_USB_PERIODIC_SOCKET "))++details;
    if(strstr(line,"AHV_USB_PERIODIC_THREAD "))++thread_rows;
}
int main(int argc,char **argv)
{
    assert(argc==2);
    errors=!strcmp(argv[1],"api-errors");overflow=!strcmp(argv[1],"overflow");
    absent=!strcmp(argv[1],"absent");history_busy=!strcmp(argv[1],"history-busy");
    interface_errors=!strcmp(argv[1],"interface-errors");
    for(unsigned i=0;i<17;++i)address_list[i]=&address_tokens[i];
    if(!overflow)address_list[1]=0;
    procs[18]=(Process){.pid=18,.name="lockdownd"};
    procs[19]=(Process){.pid=19,.name="lockdownd-extra"};
    if(absent)procs[18].pid=0;
    int cc=!strcmp(argv[1],"commcenter");
    if(cc)procs[20]=(Process){.pid=20,.name="CommCenter"};
    if(overflow)for(unsigned i=20;i<30;++i)procs[i]=(Process){.pid=i,.name="lockdownd"};
    assert(!ahv_periodic_count() && !ahv_periodic_sample(0));
    assert(!ahv_periodic_lockdown_listener_ready());
    ahv_periodic_poll();assert(ahv_periodic_count()==1);
    const AhvPeriodicSample *r=ahv_periodic_sample(0);assert(r && r->sequence==1);
    assert(r->end_tick>=r->begin_tick && r->calendar.valid);
    assert(lookups==256 && !interface_refs && !list_refs);
    for(unsigned i=0;i<257;++i)assert(!procs[i].held && !procs[i].file_held);
    assert(r->process_count==(absent?0u:(overflow||cc?2u:1u)));
    assert(r->socket_count==(absent?0u:(overflow?8u:(cc?4u:2u))));
    assert(r->process_overflow==(overflow?9u:0u));
    assert(r->socket_overflow==(overflow?504u:0u));
    if(cc)assert(r->processes[1].kind==2 && r->commcenter_thread.pid==20 &&
                 !r->commcenter_thread.available && r->commcenter_thread.result==-1);
    if(!absent) {
        assert(r->processes[0].fd_attempts==256);
        assert(r->sockets[0].type_rc==(errors?71:0));
        assert(r->main_thread.pid==18 && !r->main_thread.available && r->main_thread.result==-1);
    }
    else assert(r->main_thread.result==-1 && r->main_thread.read_result==-1);
    assert(r->history_rc==(history_busy?-2:0));
    assert(r->interface_list_rc==(absent?-1:(interface_errors?12:0)));
    assert(r->loopback_127001==!(absent||errors||interface_errors));
    assert(ahv_periodic_lockdown_listener_ready()==!(absent||errors||overflow||interface_errors));
    if(!strcmp(argv[1],"normal"))listener_cases(r);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    if(!strcmp(argv[1],"normal")) {
        assert(!ahv_periodic_lockdown_delayed_ready());
        uint64_t saved=ticks;
        ticks=r->end_tick+UINT64_C(1800000000)-0x101;
        assert(!ahv_periodic_lockdown_delayed_ready());
        ticks++;assert(ahv_periodic_lockdown_delayed_ready());
        ticks=r->end_tick-0x101;assert(!ahv_periodic_lockdown_delayed_ready());
        ticks=saved;
    }
#endif
    uint64_t base=r->begin_tick;
    unsigned calls=lookups;
    ahv_periodic_poll();assert(ahv_periodic_count()==1 && lookups==calls);
    if(!strcmp(argv[1],"freeze")) {
        ahv_periodic_freeze();ticks+=AHV_PERIODIC_INTERVAL_TICKS;
        ahv_periodic_poll();assert(ahv_periodic_count()==1);
    } else if(!strcmp(argv[1],"rollback")) {
        ticks=base-1000;ahv_periodic_poll();assert(ahv_periodic_count()==1);
        assert(!ahv_periodic_lockdown_listener_ready());
        ticks=base+AHV_PERIODIC_INTERVAL_TICKS;ahv_periodic_poll();assert(ahv_periodic_count()==1);
    } else {
        if(!strcmp(argv[1],"late")) {
            ticks=base+4*AHV_PERIODIC_INTERVAL_TICKS;
            ahv_periodic_poll();assert(ahv_periodic_count()==2);
            assert(ahv_periodic_sample(1)->missed_intervals==3);
        }
        while(ahv_periodic_count()<AHV_PERIODIC_CAPACITY) {
            const AhvPeriodicSample *last=ahv_periodic_sample(ahv_periodic_count()-1);
            ticks=last->begin_tick+AHV_PERIODIC_INTERVAL_TICKS;
            if(!strcmp(argv[1],"change") && ahv_periodic_count()==10)errors=1;
            ahv_periodic_poll();
            assert(ahv_periodic_lockdown_listener_ready()==!(absent||errors||overflow||interface_errors));
        }
        assert(!ahv_periodic_sample(AHV_PERIODIC_CAPACITY));calls=lookups;
        ticks+=AHV_PERIODIC_INTERVAL_TICKS;ahv_periodic_poll();assert(lookups==calls);
        ahv_periodic_freeze();
    }
    ahv_periodic_dump(0);ahv_periodic_dump(periodic_logger);
    assert(rows==ahv_periodic_count());
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    assert(thread_rows==3*rows);
#else
    assert(thread_rows==2*rows);
#endif
    assert(details==(absent?0u:(overflow?8u:(!strcmp(argv[1],"change")||cc?4u:2u))));
    for(unsigned i=0;i<257;++i)assert(!procs[i].held && !procs[i].file_held);
    assert(!interface_refs && !list_refs);
    puts("SYNTHETIC_PERIODIC_SNAPSHOT_PASS");return 0;
}
