/* SPDX-License-Identifier: MIT */
#include "snapshot_periodic.h"
#include "native_snapshot.h"
#include "snapshot_abi.h"
#include <stddef.h>
#ifndef AHV_PERIODIC_FRAME_PRINT_CAP
#define AHV_PERIODIC_FRAME_PRINT_CAP 8u
#endif
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
#include "receive_abi.h"
#include "native_thread_capture.h"
#endif
#ifndef AHV_PERIODIC_THREAD_SAMPLE
#define AHV_PERIODIC_THREAD_SAMPLE(p,r) do { (void)(p); (r)->result=-1; } while(0)
#endif
#ifndef AHV_PERIODIC_BOOTSTRAP_STATUS
#define AHV_PERIODIC_BOOTSTRAP_STATUS(p,v,r) ((void)(p),(void)(v),(void)(r),-1)
#endif
#ifndef AHV_PERIODIC_COMMCENTER_THREAD_SAMPLE
#define AHV_PERIODIC_COMMCENTER_THREAD_SAMPLE(p,r) do { (void)(p); (r)->result=-1; } while(0)
#endif
static AhvPeriodicSample samples[AHV_PERIODIC_CAPACITY];
static uint32_t count,writer,frozen,missed,missed_clipped;
static uint32_t lockdown_listener_ready;
static uint64_t next_tick,last_tick;
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
#ifndef AHV_USB_LISTENER_EXTRA_DELAY_SECONDS
#define AHV_USB_LISTENER_EXTRA_DELAY_SECONDS 75u
#endif
static uint64_t first_listener_tick;
static uint32_t first_listener_published;
uint32_t ahv_periodic_lockdown_delayed_ready(void)
{
    if(!__atomic_load_n(&first_listener_published,__ATOMIC_ACQUIRE) ||
       !ahv_periodic_lockdown_listener_ready())return 0;
    uint64_t now=AHV_SNAPSHOT_TICK();
    return now>=first_listener_tick && now-first_listener_tick>=
        (uint64_t)AHV_USB_LISTENER_EXTRA_DELAY_SECONDS*24000000u;
}
#endif
static int exact(const char *name,const char *expected,unsigned length)
{
    if(!name)return 0;
    for(unsigned i=0;i<length;++i)if(name[i]!=expected[i])return 0;
    return 1;
}
static void sockets(AhvPeriodicSample *row,void *process,AhvPeriodicProcess *p)
{
    for(unsigned fd=0;fd<AHV_SNAPSHOT_FD_LIMIT;++fd) {
        void *file=0,*socket=0;++p->fd_attempts;
        if(AHV_SNAPSHOT_FP_SOCKET(process,fd,&file,&socket))continue;
        ++p->sockets;
        if(!file || !socket) {
            ++p->errors;
            if(file && AHV_SNAPSHOT_FP_DROP(process,fd,file))++p->drop_errors;
            continue;
        }
        if(row->socket_count==AHV_PERIODIC_SOCKET_CAPACITY) {
            ++row->socket_overflow;
            if(AHV_SNAPSHOT_FP_DROP(process,fd,file))++p->drop_errors;
            continue;
        }
        AhvPeriodicSocket *s=&row->sockets[row->socket_count++];
        s->pid=p->pid;s->version=p->version;s->fd=fd;s->option_bytes=4;
        uint8_t address[128]={0};
        s->type_rc=AHV_SNAPSHOT_SOCK_TYPE(socket,&s->domain,&s->type,&s->protocol);
        s->name_rc=AHV_SNAPSHOT_SOCK_NAME(socket,address,sizeof(address));
        for(unsigned i=0;i<sizeof(s->address);++i)s->address[i]=address[i];
        s->listen_rc=AHV_SNAPSHOT_SOCK_LISTEN(socket,&s->accepting,&s->option_bytes);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
        s->nread_rc=s->nwrite_rc=s->rcvbuf_rc=-1;
        s->nread=s->nwrite=s->rcvbuf=-1;
        if(!s->type_rc && !s->name_rc && s->domain==2 && s->type==1 && s->protocol==6 &&
           s->address[2]==0xf2 && s->address[3]==0x7e) {
            s->nread_length=s->nwrite_length=s->rcvbuf_length=4;
            s->nread_rc=AHV_RECEIVE_OPTION(socket,0x1020,&s->nread,&s->nread_length);
            s->nwrite_rc=AHV_RECEIVE_OPTION(socket,0x1024,&s->nwrite,&s->nwrite_length);
            s->rcvbuf_rc=AHV_RECEIVE_OPTION(socket,0x1002,&s->rcvbuf,&s->rcvbuf_length);
        }
#endif
        s->drop_rc=AHV_SNAPSHOT_FP_DROP(process,fd,file);
        if(s->type_rc || s->name_rc || s->listen_rc)++p->errors;
        if(s->drop_rc)++p->drop_errors;
    }
}
static void processes(AhvPeriodicSample *row)
{
    for(unsigned pid=1;pid<=AHV_SNAPSHOT_PID_LIMIT;++pid) {
        void *p=AHV_SNAPSHOT_FIND_PID(pid);
        if(!p)continue;
        const char *name=AHV_SNAPSHOT_NAME(p);
        uint32_t kind=exact(name,"lockdownd",sizeof("lockdownd"))?1u:
                      (exact(name,"CommCenter",sizeof("CommCenter"))?2u:0u);
        if(kind) {
            if(row->process_count==AHV_PERIODIC_PROCESS_CAPACITY)++row->process_overflow;
            else {
                AhvPeriodicProcess *r=&row->processes[row->process_count++];
                r->pid=AHV_SNAPSHOT_PID(p);r->version=AHV_SNAPSHOT_VERSION(p);
                r->kind=kind;r->exiting=AHV_SNAPSHOT_EXITING(p);sockets(row,p,r);
                if(kind==1 && !row->main_thread.pid) {
                    row->main_thread.pid=r->pid;row->main_thread.version=r->version;
                    AHV_PERIODIC_THREAD_SAMPLE(p,&row->main_thread);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
                    row->usb_thread.pid=r->pid;row->usb_thread.version=r->version;
                    ahv_usb_thread_sample(p,&row->usb_thread);
#endif
                } else if(kind==2 && !row->commcenter_thread.pid) {
                    row->commcenter_thread.pid=r->pid;row->commcenter_thread.version=r->version;
                    AHV_PERIODIC_COMMCENTER_THREAD_SAMPLE(p,&row->commcenter_thread);
                    row->commcenter_checkin_rc=AHV_PERIODIC_BOOTSTRAP_STATUS(
                        r->pid,r->version,&row->commcenter_checkin);
                }
            }
        }
        AHV_SNAPSHOT_RELEASE_PID(p);
    }
}
static void loopback(AhvPeriodicSample *row)
{
    void *interface=0;
    row->interface_find_rc=AHV_SNAPSHOT_FIND_IF("lo0",&interface);
    row->interface_list_rc=-1;row->interface_release_rc=-1;
    if(row->interface_find_rc || !interface)return;
    row->interface_flags=AHV_SNAPSHOT_IF_FLAGS(interface);
    void **list=0;
    row->interface_list_rc=AHV_SNAPSHOT_IF_LIST(interface,&list);
    if(!row->interface_list_rc && list) {
        unsigned i=0;
        for(;i<AHV_SNAPSHOT_ADDRESS_CAPACITY && list[i];++i) {
            uint8_t address[128]={0};
            int rc=AHV_SNAPSHOT_ADDR_COPY(list[i],address,sizeof(address));
            ++row->loopback_address_count;
            if(!rc && address[0]>=8 && address[1]==2 && address[4]==127 &&
               address[5]==0 && address[6]==0 && address[7]==1)
                row->loopback_127001=1;
        }
        AHV_SNAPSHOT_FREE_ADDR_LIST(list);
    }
    row->interface_release_rc=AHV_SNAPSHOT_RELEASE_IF(interface);
}
int ahv_periodic_sample_has_lockdown_listener(const AhvPeriodicSample *r)
{
    if(!r || r->process_overflow || r->socket_overflow ||
       r->process_count>AHV_PERIODIC_PROCESS_CAPACITY ||
       r->socket_count>AHV_PERIODIC_SOCKET_CAPACITY ||
       r->interface_find_rc || r->interface_list_rc || r->interface_release_rc ||
       !(r->interface_flags&1u) || !r->loopback_127001)return 0;
    for(unsigned i=0;i<r->socket_count;++i) {
        const AhvPeriodicSocket *s=&r->sockets[i];const uint8_t *a=s->address;
        if(s->type_rc || s->name_rc || s->listen_rc || s->drop_rc ||
           s->domain!=2 || s->type!=1 || s->protocol!=6 || !s->accepting ||
           s->option_bytes!=4 || a[0]<8 || a[1]!=2 || a[2]!=0xf2 || a[3]!=0x7e)
            continue;
        int any=!(a[4]|a[5]|a[6]|a[7]);
        int local=a[4]==127 && !a[5] && !a[6] && a[7]==1;
        if(!any && !local)continue;
        for(unsigned j=0;j<r->process_count;++j) {
            const AhvPeriodicProcess *p=&r->processes[j];
            if(p->kind==1 && p->pid && p->pid==s->pid && p->version==s->version &&
               !p->exiting && !p->errors && !p->drop_errors)return 1;
        }
    }
    return 0;
}
uint32_t ahv_periodic_lockdown_listener_ready(void)
{return __atomic_load_n(&lockdown_listener_ready,__ATOMIC_ACQUIRE);}
void ahv_periodic_poll(void)
{
    if(__atomic_load_n(&frozen,__ATOMIC_ACQUIRE) ||
       __atomic_load_n(&count,__ATOMIC_ACQUIRE)==AHV_PERIODIC_CAPACITY)return;
    uint64_t now=AHV_SNAPSHOT_TICK();
    if(next_tick && now>=last_tick && now<next_tick)return;
    uint32_t expected=0;
    if(!__atomic_compare_exchange_n(&writer,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return;
    if(__atomic_load_n(&frozen,__ATOMIC_ACQUIRE))goto done;
    if(last_tick && now<last_tick) {
        __atomic_store_n(&lockdown_listener_ready,0,__ATOMIC_RELEASE);
        __atomic_store_n(&frozen,1,__ATOMIC_RELEASE);goto done;
    }
    unsigned slot=__atomic_load_n(&count,__ATOMIC_ACQUIRE);
    if(slot==AHV_PERIODIC_CAPACITY)goto done;
    if(next_tick && now>next_tick) {
        /* Saturating bounded division without an unavailable ARM runtime helper. */
        uint64_t delta=now-next_tick;
        for(unsigned i=0;i<AHV_PERIODIC_CAPACITY && delta>=AHV_PERIODIC_INTERVAL_TICKS;++i) {
            ++missed;delta-=AHV_PERIODIC_INTERVAL_TICKS;
        }
        if(delta>=AHV_PERIODIC_INTERVAL_TICKS)missed_clipped=1;
    }
    AhvPeriodicSample *row=&samples[slot];
    row->sequence=slot+1;row->missed_intervals=missed;row->missed_clipped=missed_clipped;
    row->begin_tick=now;
    row->main_thread.result=row->main_thread.read_result=-1;
    row->commcenter_thread.result=row->commcenter_thread.read_result=-1;
    row->commcenter_checkin_rc=-1;
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    row->usb_thread.result=row->usb_thread.read_result=-1;
#endif
    ahv_log_calendar(&row->calendar);
    AhvProcessObserverSnapshot history={0};
    row->history_rc=ahv_observer_snapshot(&history);
    if(!row->history_rc) {
        row->events=history.count;row->overflow=history.overflow;
        row->contention=history.contention_dropped;row->exec_instances=history.exec_instances;
        row->restarts=history.exec_restarts_lower_bound;row->qualified=history.coverage_qualified;
    }
    processes(row);loopback(row);row->end_tick=AHV_SNAPSHOT_TICK();
    uint32_t listener=(uint32_t)ahv_periodic_sample_has_lockdown_listener(row);
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    if(listener && !__atomic_load_n(&first_listener_published,__ATOMIC_RELAXED)) {
        first_listener_tick=row->end_tick;
        __atomic_store_n(&first_listener_published,1,__ATOMIC_RELEASE);
    }
#endif
    __atomic_store_n(&lockdown_listener_ready,listener,__ATOMIC_RELEASE);
    last_tick=now;
    if(now>UINT64_MAX-AHV_PERIODIC_INTERVAL_TICKS)__atomic_store_n(&frozen,1,__ATOMIC_RELEASE);
    else next_tick=now+AHV_PERIODIC_INTERVAL_TICKS;
    __atomic_store_n(&count,slot+1,__ATOMIC_RELEASE);
done:
    __atomic_store_n(&writer,0,__ATOMIC_RELEASE);
}
void ahv_periodic_freeze(void) {__atomic_store_n(&frozen,1,__ATOMIC_RELEASE);}
uint32_t ahv_periodic_count(void) {return __atomic_load_n(&count,__ATOMIC_ACQUIRE);}
const AhvPeriodicSample *ahv_periodic_sample(uint32_t index)
{return index<ahv_periodic_count()?&samples[index]:0;}
static int equal_sockets(const AhvPeriodicSample *a,const AhvPeriodicSample *b)
{
    if(!a || a->process_count!=b->process_count || a->process_overflow!=b->process_overflow ||
       a->socket_count!=b->socket_count || a->socket_overflow!=b->socket_overflow)return 0;
    const uint8_t *x=(const uint8_t *)a->processes,*y=(const uint8_t *)b->processes;
    for(unsigned i=0;i<sizeof(a->processes);++i)if(x[i]!=y[i])return 0;
    for(unsigned j=0;j<AHV_PERIODIC_SOCKET_CAPACITY;++j) {
        x=(const uint8_t *)&a->sockets[j];y=(const uint8_t *)&b->sockets[j];
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
        const unsigned size=offsetof(AhvPeriodicSocket,nread_rc);
#else
        const unsigned size=sizeof(AhvPeriodicSocket);
#endif
        for(unsigned i=0;i<size;++i)if(x[i]!=y[i])return 0;
    }
    return 1;
}
void ahv_periodic_dump(AhvLogPrint log)
{
    if(!log)return;
    uint32_t length=ahv_periodic_count(),detail=0;
    log("AHV_USB_PERIODIC_BEGIN abi=1 count=%u capacity=%u interval_ms=5000 pid_limit=%u fd_limit=%u frozen=%u\n",
        length,AHV_PERIODIC_CAPACITY,AHV_SNAPSHOT_PID_LIMIT,AHV_SNAPSHOT_FD_LIMIT,
        __atomic_load_n(&frozen,__ATOMIC_ACQUIRE));
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
    uint32_t published=__atomic_load_n(&first_listener_published,__ATOMIC_ACQUIRE);
    log("AHV_USB_PERIODIC_ATTACH_DELAY seconds=%u listener_stamped=%u first=%08x/%08x scope=diagnostic-first-completed-positive-census\n",AHV_USB_LISTENER_EXTRA_DELAY_SECONDS,published,(uint32_t)(first_listener_tick>>32),(uint32_t)first_listener_tick);
#endif
    for(unsigned i=0;i<length;++i) {
        const AhvPeriodicSample *r=&samples[i];
        int shared=i && equal_sockets(&samples[i-1],r);
        if(!shared)detail=i+1;
        log("AHV_USB_PERIODIC_SAMPLE sequence=%u begin=%08x/%08x end=%08x/%08x calendar_valid=%u seconds=%d microseconds=%d missed=%u missed_clipped=%u history_rc=%d events=%u overflow=%u contention=%u exec=%u restarts=%u qualified=%u processes=%u process_overflow=%u sockets=%u socket_overflow=%u socket_detail_sequence=%u lo0_find=%d flags=%x list=%d release=%d addresses=%u ipv4_127001=%u\n",
            r->sequence,(uint32_t)(r->begin_tick>>32),(uint32_t)r->begin_tick,
            (uint32_t)(r->end_tick>>32),(uint32_t)r->end_tick,r->calendar.valid,
            r->calendar.calendar.seconds,r->calendar.calendar.microseconds,r->missed_intervals,r->missed_clipped,
            r->history_rc,r->events,r->overflow,r->contention,r->exec_instances,r->restarts,r->qualified,
            r->process_count,r->process_overflow,r->socket_count,r->socket_overflow,detail,
            r->interface_find_rc,r->interface_flags,r->interface_list_rc,r->interface_release_rc,
            r->loopback_address_count,r->loopback_127001);
        if(!shared) {
            for(unsigned j=0;j<r->process_count;++j) {
                const AhvPeriodicProcess *p=&r->processes[j];
                log("AHV_USB_PERIODIC_PROCESS sequence=%u pid=%u version=%u kind=%u exiting=%u fd_attempts=%u sockets=%u errors=%u drop_errors=%u\n",
                    r->sequence,p->pid,p->version,p->kind,p->exiting,p->fd_attempts,p->sockets,p->errors,p->drop_errors);
            }
            for(unsigned j=0;j<r->socket_count;++j) {
                const AhvPeriodicSocket *s=&r->sockets[j];const uint8_t *a=s->address;
                log("AHV_USB_PERIODIC_SOCKET sequence=%u index=%u pid=%u version=%u fd=%u type_rc=%d name_rc=%d listen_rc=%d drop_rc=%d domain=%d type=%d protocol=%d accepting=%d option_bytes=%d length=%u family=%u port=%u ipv4=%u.%u.%u.%u\n",
                    r->sequence,j,s->pid,s->version,s->fd,s->type_rc,s->name_rc,s->listen_rc,s->drop_rc,
                    s->domain,s->type,s->protocol,s->accepting,s->option_bytes,a[0],a[1],
                    ((unsigned)a[2]<<8)|a[3],a[4],a[5],a[6],a[7]);
            }
        }
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
        for(unsigned j=0;j<r->socket_count;++j) {
            const AhvPeriodicSocket *s=&r->sockets[j];
            if(!s->name_rc && s->domain==2 && s->address[2]==0xf2 && s->address[3]==0x7e)
                log("AHV_USB_PERIODIC_QUEUE sequence=%u fd=%u accepting=%d nread_rc=%d length=%d nread=%d nwrite_rc=%d length=%d nwrite=%d rcvbuf_rc=%d length=%d rcvbuf=%d\n",r->sequence,s->fd,s->accepting,s->nread_rc,s->nread_length,s->nread,s->nwrite_rc,s->nwrite_length,s->nwrite,s->rcvbuf_rc,s->rcvbuf_length,s->rcvbuf);
        }
        const unsigned thread_count=3;
#else
        const unsigned thread_count=2;
#endif
        for(unsigned k=0;k<thread_count;++k) {
            const AhvPeriodicThread *t=k?&r->commcenter_thread:&r->main_thread;
#if defined(AHV_USB_RECEIVE_CAPTURE) && AHV_USB_RECEIVE_CAPTURE
            if(k==2)t=&r->usb_thread;
#endif
            log("AHV_USB_PERIODIC_THREAD sequence=%u kind=%u pid=%u version=%u available=%u thread=%08x result=%d read_result=%d flags=%u words=%u pc=%08x lr=%08x sp=%08x fp=%08x cpsr=%08x frames=%u frame_print_cap=%u\n",
                r->sequence,k+1,t->pid,t->version,t->available,t->thread_id,t->result,t->read_result,
                t->flags,t->word_count,t->regs[15],t->regs[14],t->regs[13],t->regs[7],t->regs[16],t->frame_count,AHV_PERIODIC_FRAME_PRINT_CAP);
            for(unsigned j=0;j<t->frame_count && j<AHV_PERIODIC_FRAME_PRINT_CAP && j<8;++j)
                log("AHV_USB_PERIODIC_FRAME sequence=%u kind=%u index=%u return=%08x\n",r->sequence,k+1,j,t->frames[j]);
        }
        const AhvBootstrapStatus *b=&r->commcenter_checkin;
        log("AHV_USB_PERIODIC_BOOTSTRAP sequence=%u pid=%u version=%u rc=%d requests=%u successes=%u errors=%u pending=%u unknown=%u last_status=%u last_sequence=%u last_rc_valid=%u last_rc=%d global_overflow=%u scope=retained-correlated-checkin-events\n",
            r->sequence,r->commcenter_thread.pid,r->commcenter_thread.version,r->commcenter_checkin_rc,
            b->observed_requests,b->successes,b->errors,b->pending,b->unknown,b->last_status,
            b->last_sequence,b->last_rc_valid,b->last_rc,b->global_overflow);
    }
    log("AHV_USB_PERIODIC_END count=%u\n",length);
}
