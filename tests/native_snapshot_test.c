/* SPDX-License-Identifier: MIT */
#include "native_snapshot.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
typedef struct { unsigned pid,held,file_held; const char *name; } Process;
static Process procs[257];
static unsigned lookups,releases,fd_calls,drops,connects,interface_refs,list_refs,free_calls,logs;
static int errors,overflow,absent,history_busy,interface_errors;
static unsigned expected_flags=37;
static uint64_t ticks=0x100000000ull;
static const uint8_t *expected_address;
static int interface_token,address_tokens[17];
static void *address_list[18];
void *fake_find(unsigned pid)
{
    assert(pid>=1 && pid<=256);++lookups;
    Process *p=&procs[pid];
    if(!p->pid)return 0;
    assert(!p->held);++p->held;return p;
}
void fake_release(void *pointer)
{
    Process *p=pointer;assert(p->held==1 && !p->file_held);--p->held;++releases;
}
unsigned fake_pid(void *pointer) { Process *p=pointer;assert(p->held);return p->pid; }
unsigned fake_version(void *pointer) { return fake_pid(pointer)+1000; }
unsigned fake_exiting(void *pointer) { assert(((Process *)pointer)->held);return 0; }
const char *fake_name(void *pointer) { Process *p=pointer;assert(p->held);return p->name; }
int fake_fp(void *pointer,unsigned fd,void **file,void **socket)
{
    Process *p=pointer;assert(p->held && !p->file_held && fd<256);++fd_calls;
    if(!overflow && fd!=3 && fd!=4)return 9;
    ++p->file_held;*file=p;*socket=p;return 0;
}
int fake_drop(void *pointer,unsigned fd,void *file)
{
    Process *p=pointer;assert(fd<256 && file==p && p->held && p->file_held==1);
    --p->file_held;++drops;return 0;
}
int fake_type(void *pointer,int *domain,int *type,int *protocol)
{
    Process *p=pointer;assert(p->held && p->file_held);
    *domain=2;*type=1;*protocol=6;return errors?71:0;
}
int fake_sock_name(void *pointer,void *buffer,unsigned bytes)
{
    Process *p=pointer;assert(p->held && p->file_held && bytes==128);
    const uint8_t address[16]={16,2,0xf2,0x7e,0,0,0,0};
    memcpy(buffer,address,sizeof(address));return errors?72:0;
}
int fake_listen(void *pointer,int *value,int *bytes)
{
    Process *p=pointer;assert(p->held && p->file_held && *bytes==4);
    if(errors) {*bytes=0;return 42;}
    *value=1;return 0;
}
int fake_if(const char *name,void **interface)
{
    assert(!strcmp(name,"lo0") && !interface_refs);
    if(absent)return 6;
    ++interface_refs;*interface=&interface_token;return 0;
}
unsigned fake_flags(void *interface)
{assert(interface==&interface_token && interface_refs);return 0x8049;}
int fake_list(void *interface,void ***output)
{
    assert(interface==&interface_token && interface_refs);
    if(interface_errors)return 12;
    list_refs=overflow?17:1;*output=address_list;return 0;
}
int fake_address(void *address,void *output,unsigned bytes)
{
    assert(bytes==128 && interface_refs && list_refs);
    assert(address>= (void *)&address_tokens[0] && address<=(void *)&address_tokens[16]);
    const uint8_t value[16]={16,2,0,0,127,0,0,1};
    memcpy(output,value,16);return errors?73:0;
}
void fake_free(void **list)
{assert(list==address_list && list_refs && interface_refs);list_refs=0;++free_calls;}
int fake_if_release(void *interface)
{assert(interface==&interface_token && interface_refs && !list_refs);--interface_refs;return 0;}
uint64_t fake_tick(void) { return ticks+=0x100; }
int fake_connect(void *socket,const uint8_t *address,int flags)
{
    assert(socket==(void *)(uintptr_t)0x1234 && address==expected_address &&
           (unsigned)flags==expected_flags);
    for(unsigned i=0;i<257;++i)assert(!procs[i].held && !procs[i].file_held);
    assert(!interface_refs && !list_refs);++connects;return 36;
}
int ahv_observer_snapshot(AhvProcessObserverSnapshot *out)
{
    if(history_busy)return -2;
    *out=(AhvProcessObserverSnapshot){.abi_version=1,.count=3,.exec_instances=1,
        .max_retained_sequence=3,.sampled_tick=fake_tick()};return 0;
}
void ahv_observer_dump(void (*logger)(const char *,...)) { assert(logger); }
void ahv_observer_dump_until(void (*logger)(const char *,...),uint32_t count)
{assert(logger && count==3);}
static void logger(const char *format,...)
{
    char line[1024];va_list args;va_start(args,format);
    int bytes=vsnprintf(line,sizeof(line),format,args);va_end(args);
    assert(bytes>0 && bytes<(int)sizeof(line));++logs;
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
    if(overflow)for(unsigned i=20;i<30;++i)procs[i]=(Process){.pid=i,.name="lockdownd"};
    uint8_t address[16]={16,2,0xf2,0x7e,127,0,0,1};expected_address=address;
    assert(!ahv_snapshot_report());
    if(!strcmp(argv[1],"unselected")) {
        address[2]=0;assert(ahv_snapshot_mux_connect((void *)(uintptr_t)0x1234,address,37)==36);
        assert(!ahv_snapshot_report() && !lookups);address[2]=0xf2;
    }
    assert(ahv_snapshot_mux_connect((void *)(uintptr_t)0x1234,address,37)==36);
    const AhvSnapshotReport *r=ahv_snapshot_report();assert(r && r->abi==1 && r->published);
    assert(r->begin_tick>0x100000000ull && r->end_tick>r->begin_tick && r->connect_result==36);
    assert(lookups==256 && !interface_refs && !list_refs);
    assert(r->pid18_found==!absent);
    if(absent)assert(!r->process_count && r->interface_find_rc==6 && !fd_calls);
    else {
        assert(r->pid18_version==1018 && !strcmp(r->pid18_name,"lockdownd"));
        assert(r->processes[0].pid==18 && r->processes[0].fd_attempts==256);
        assert(r->socket_count==(overflow?64u:2u) && drops==(overflow?8u*256u:2u));
        assert(r->sockets[0].type_rc==(errors?71:0) && r->sockets[0].listen_rc==(errors?42:0));
        assert(r->interface_list_rc==(interface_errors?12:0) && !r->interface_release_rc);
        assert(r->address_count==(interface_errors?0u:(overflow?16u:1u)));
        assert(free_calls==(interface_errors?0u:1u));
    }
    if(overflow)assert(r->process_count==8 && r->process_overflow==3 &&
                       r->socket_overflow==8u*256u-64u && r->address_overflow==1);
    assert(r->history_begin_rc==(history_busy?-2:0) && r->history_end_rc==(history_busy?-2:0));
    assert(ahv_snapshot_mux_connect((void *)(uintptr_t)0x1234,address,37)==36);
    assert(lookups==256 && r->ignored_connects>0 && connects>=2);
    assert(releases==(absent?1u:(overflow?12u:2u)));
    ahv_snapshot_dump(logger);assert(logs>3);
    puts("SYNTHETIC_KERNEL_SNAPSHOT_PASS");return 0;
}
