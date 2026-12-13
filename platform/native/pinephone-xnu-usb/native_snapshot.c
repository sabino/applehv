/* SPDX-License-Identifier: MIT */
/* Bounded, read-only connect-boundary diagnostic. The generated ABI header is
 * selected by the original kernel hash and checked against the loaded profile.
 * No process, interface, socket or authentication state is changed here. */
#include "native_snapshot.h"
#include "process_observer.h"
#include "snapshot_abi.h"
#include <stddef.h>
static AhvSnapshotReport report={.abi=1};
static uint32_t state;
static int exact_name(const char *name)
{
    static const char target[]="lockdownd";
    if(!name)return 0;
    for(unsigned i=0;i<sizeof(target);++i)if(name[i]!=target[i])return 0;
    return 1;
}
static void copy_name(char out[16],const char *name)
{
    unsigned i=0;
    if(name)for(;i<15 && name[i];++i)out[i]=name[i];
    for(;i<16;++i)out[i]=0;
}
static void sockets(void *process,AhvSnapshotProcess *row)
{
    for(unsigned fd=0;fd<AHV_SNAPSHOT_FD_LIMIT;++fd) {
        void *file=0,*socket=0;
        ++row->fd_attempts;
        int rc=AHV_SNAPSHOT_FP_SOCKET(process,fd,&file,&socket);
        /* Failed fp_getfsock owns no caller reference. Its own error path
         * releases any temporary fileproc before returning. */
        if(rc)continue;
        ++row->sockets;
        if(!file || !socket) {
            ++row->socket_errors;
            if(file && AHV_SNAPSHOT_FP_DROP(process,fd,file))++row->drop_errors;
            continue;
        }
        if(report.socket_count==AHV_SNAPSHOT_SOCKET_CAPACITY) {
            ++report.socket_overflow;
            if(AHV_SNAPSHOT_FP_DROP(process,fd,file))++row->drop_errors;
            continue;
        }
        AhvSnapshotSocket *s=&report.sockets[report.socket_count++];
        s->pid=row->pid;s->version=row->version;s->fd=fd;
        s->option_bytes=sizeof(s->accepting);
        s->type_rc=AHV_SNAPSHOT_SOCK_TYPE(socket,&s->domain,&s->type,&s->protocol);
        s->name_rc=AHV_SNAPSHOT_SOCK_NAME(socket,s->address,sizeof(s->address));
        s->listen_rc=AHV_SNAPSHOT_SOCK_LISTEN(socket,&s->accepting,&s->option_bytes);
        s->drop_rc=AHV_SNAPSHOT_FP_DROP(process,fd,file);
        if(s->type_rc || s->name_rc || s->listen_rc)++row->socket_errors;
        if(s->drop_rc)++row->drop_errors;
    }
}
static void processes(void)
{
    /* Deliberately bounded referenced lookup. An absent PID within this range
     * is an observation, not a claim about unexamined higher PIDs. */
    for(unsigned pid=1;pid<=AHV_SNAPSHOT_PID_LIMIT;++pid) {
        void *p=AHV_SNAPSHOT_FIND_PID(pid);
        if(!p)continue;
        uint32_t actual=AHV_SNAPSHOT_PID(p),version=AHV_SNAPSHOT_VERSION(p);
        const char *name=AHV_SNAPSHOT_NAME(p);
        if(pid==18) {
            report.pid18_found=1;report.pid18_version=version;
            report.pid18_exiting=AHV_SNAPSHOT_EXITING(p);
            copy_name(report.pid18_name,name);
        }
        if(exact_name(name)) {
            if(report.process_count==AHV_SNAPSHOT_PROCESS_CAPACITY)
                ++report.process_overflow;
            else {
                AhvSnapshotProcess *r=&report.processes[report.process_count++];
                r->pid=actual;r->version=version;r->exiting=AHV_SNAPSHOT_EXITING(p);
                copy_name(r->name,name);sockets(p,r);
            }
        }
        AHV_SNAPSHOT_RELEASE_PID(p);
    }
}
static void loopback(void)
{
    void *interface=0;
    report.interface_find_rc=AHV_SNAPSHOT_FIND_IF("lo0",&interface);
    report.interface_list_rc=-1;report.interface_release_rc=-1;
    if(report.interface_find_rc || !interface)return;
    report.interface_flags=AHV_SNAPSHOT_IF_FLAGS(interface);
    void **list=0;
    report.interface_list_rc=AHV_SNAPSHOT_IF_LIST(interface,&list);
    if(!report.interface_list_rc && list) {
        unsigned i=0;
        for(;i<AHV_SNAPSHOT_ADDRESS_CAPACITY && list[i];++i) {
            AhvSnapshotAddress *a=&report.addresses[report.address_count++];
            a->rc=AHV_SNAPSHOT_ADDR_COPY(list[i],a->address,sizeof(a->address));
        }
        if(i==AHV_SNAPSHOT_ADDRESS_CAPACITY && list[i])report.address_overflow=1;
        AHV_SNAPSHOT_FREE_ADDR_LIST(list);
    }
    report.interface_release_rc=AHV_SNAPSHOT_RELEASE_IF(interface);
}
int ahv_snapshot_mux_connect(void *socket,const uint8_t *address,int flags)
{
    /* Stock sockaddr_in: length16, AF_INET2, network-order port62078.
     * The hook is already scoped to the exact stock Mux callsite. */
    uint32_t expected=0;
    int selected=address && address[0]==16 && address[1]==2 &&
                 address[2]==0xf2 && address[3]==0x7e;
    int owner=selected && __atomic_compare_exchange_n(&state,&expected,1,0,
                                                       __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    if(owner) {
        report.claimed=1;report.begin_tick=AHV_SNAPSHOT_TICK();
        report.history_begin_rc=ahv_observer_snapshot(&report.history_begin);
        report.requested_socket=(uint32_t)(uintptr_t)socket;
        report.requested_flags=(uint32_t)flags;
        for(unsigned i=0;i<16;++i)report.requested_address[i]=address[i];
        processes();loopback();
    } else __atomic_fetch_add(&report.ignored_connects,1,__ATOMIC_RELAXED);
    int result=AHV_SNAPSHOT_REAL_CONNECT(socket,address,flags);
    if(owner) {
        report.connect_result=result;report.end_tick=AHV_SNAPSHOT_TICK();
        report.history_end_rc=ahv_observer_snapshot(&report.history_end);
        report.published=1;__atomic_store_n(&state,2,__ATOMIC_RELEASE);
    }
    return result;
}
const AhvSnapshotReport *ahv_snapshot_report(void)
{return __atomic_load_n(&state,__ATOMIC_ACQUIRE)==2?&report:0;}
static uint32_t port(const uint8_t *a)
{return ((uint32_t)a[2]<<8)|a[3];}
static void address(AhvSnapshotPrint log,const char *kind,uint32_t index,
                    const uint8_t *a,int rc)
{
    log("AHV_USB_KERNEL_ADDRESS kind=%s index=%u rc=%d length=%u family=%u ipv4_valid=%u port=%u ipv4=%u.%u.%u.%u\n",
        kind,index,rc,a[0],a[1],rc==0 && a[0]>=8 && a[1]==2,
        port(a),a[4],a[5],a[6],a[7]);
}
static void history(AhvSnapshotPrint log,const char *edge,int rc,
                    const AhvProcessObserverSnapshot *s)
{
    log("AHV_USB_KERNEL_HISTORY edge=%s rc=%d tick=%08x/%08x count=%u max_sequence=%u attempted=%u overflow=%u contention=%u exec_instances=%u scoped_instances=%u exec_restarts_lower_bound=%u coverage_qualified=%u start_flags=%u\n",
        edge,rc,(uint32_t)(s->sampled_tick>>32),(uint32_t)s->sampled_tick,
        s->count,s->max_retained_sequence,s->attempted,s->overflow,s->contention_dropped,
        s->exec_instances,s->scoped_instances,s->exec_restarts_lower_bound,
        s->coverage_qualified,s->start_flags);
}
void ahv_snapshot_dump(AhvSnapshotPrint log)
{
    if(!log)return;
    const AhvSnapshotReport *r=ahv_snapshot_report();
    log("AHV_USB_KERNEL_SNAPSHOT_BEGIN abi=1 available=%u state=%u pid_limit=%u fd_limit=%u scope=stock-mux-bsd-connect-boundary\n",
        r!=0,__atomic_load_n(&state,__ATOMIC_ACQUIRE),AHV_SNAPSHOT_PID_LIMIT,AHV_SNAPSHOT_FD_LIMIT);
    if(r) {
        log("AHV_USB_KERNEL_CONNECT begin=%08x/%08x end=%08x/%08x socket=%08x flags=%u result=%d ignored=%u\n",
            (uint32_t)(r->begin_tick>>32),(uint32_t)r->begin_tick,
            (uint32_t)(r->end_tick>>32),(uint32_t)r->end_tick,r->requested_socket,
            r->requested_flags,r->connect_result,__atomic_load_n(&report.ignored_connects,__ATOMIC_RELAXED));
        history(log,"begin",r->history_begin_rc,&r->history_begin);
        history(log,"end",r->history_end_rc,&r->history_end);
        address(log,"requested",0,r->requested_address,0);
        log("AHV_USB_KERNEL_PID18 found=%u version=%u exiting=%u name=%s\n",
            r->pid18_found,r->pid18_version,r->pid18_exiting,r->pid18_name);
        log("AHV_USB_KERNEL_PROCESS_COUNT count=%u overflow=%u higher_pids_unexamined=1\n",
            r->process_count,r->process_overflow);
        for(unsigned i=0;i<r->process_count;++i) {
            const AhvSnapshotProcess *p=&r->processes[i];
            log("AHV_USB_KERNEL_PROCESS pid=%u version=%u name=%s exiting=%u fd_attempts=%u sockets=%u socket_errors=%u drop_errors=%u higher_fds_unexamined=1\n",
                p->pid,p->version,p->name,p->exiting,p->fd_attempts,p->sockets,p->socket_errors,p->drop_errors);
        }
        log("AHV_USB_KERNEL_SOCKET_COUNT count=%u overflow=%u\n",r->socket_count,r->socket_overflow);
        for(unsigned i=0;i<r->socket_count;++i) {
            const AhvSnapshotSocket *s=&r->sockets[i];
            log("AHV_USB_KERNEL_SOCKET index=%u pid=%u version=%u fd=%u type_rc=%d domain=%d type=%d protocol=%d listen_rc=%d accepting=%d option_bytes=%d name_rc=%d drop_rc=%d\n",
                i,s->pid,s->version,s->fd,s->type_rc,s->domain,s->type,s->protocol,
                s->listen_rc,s->accepting,s->option_bytes,s->name_rc,s->drop_rc);
            address(log,"socket",i,s->address,s->name_rc);
        }
        log("AHV_USB_KERNEL_LO0 find_rc=%d flags=%x up=%u list_rc=%d address_count=%u overflow=%u release_rc=%d\n",
            r->interface_find_rc,r->interface_flags,!!(r->interface_flags&1u),
            r->interface_list_rc,r->address_count,r->address_overflow,r->interface_release_rc);
        for(unsigned i=0;i<r->address_count;++i)
            address(log,"lo0",i,r->addresses[i].address,r->addresses[i].rc);
    }
    /* Lifecycle history was installed at boot, independent of delayed USB. */
    if(r && !r->history_end_rc)ahv_observer_dump_until(log,r->history_end.count);
    else ahv_observer_dump(log);
    log("AHV_USB_KERNEL_SNAPSHOT_END available=%u\n",r!=0);
}
