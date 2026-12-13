/* SPDX-License-Identifier: MIT */
#include "native_receive_capture.h"
#include "native_thread_capture.h"
#include "native_snapshot.h"
#include "snapshot_abi.h"
#include "thread_abi.h"
#include "receive_abi.h"
static AhvReceiveCall calls[AHV_RECV_CAPTURE_CAPACITY];
static uint32_t gate,count,frozen,overflow,contention,late,observed,freeze_complete;
static int acquire(void)
{
    uint32_t idle=0;
    return __atomic_compare_exchange_n(&gate,&idle,1,0,__ATOMIC_ACQUIRE,__ATOMIC_RELAXED);
}
static void unlock(void) {__atomic_store_n(&gate,0,__ATOMIC_RELEASE);}
static int exact(void *p)
{
    const char *n=AHV_SNAPSHOT_NAME(p);static const char wanted[]="lockdownd";
    if(!n)return 0;
    for(unsigned i=0;i<sizeof(wanted);++i)if(n[i]!=wanted[i])return 0;
    return 1;
}
static int selected(void *p,const uint32_t *a,AhvReceiveCall *row)
{
    if(!p || !a || !AHV_THREAD_SAFE_CONTEXT() ||
       p!=AHV_THREAD_CURRENT_PROCESS() || !exact(p) ||
       AHV_SNAPSHOT_EXITING(p) || a[0]>=AHV_SNAPSHOT_FD_LIMIT)return 0;
    void *file=0,*so=0;
    if(AHV_SNAPSHOT_FP_SOCKET(p,a[0],&file,&so))return 0;
    int ok=0;
    if(file && so) {
        int domain=0,type=0,protocol=0,accepting=0,length=4;
        uint8_t address[128]={0};
        if(!AHV_SNAPSHOT_SOCK_TYPE(so,&domain,&type,&protocol) &&
           domain==2 && type==1 && protocol==6 &&
           !AHV_SNAPSHOT_SOCK_NAME(so,address,sizeof(address)) &&
           address[0]>=8 && address[1]==2 && address[2]==0xf2 && address[3]==0x7e &&
           address[4]==127 && !address[5] && !address[6] && address[7]==1 &&
           !AHV_SNAPSHOT_SOCK_LISTEN(so,&accepting,&length) && !accepting && length==4) {
            row->nread=-1;row->nread_length=4;
            row->nread_rc=AHV_RECEIVE_NREAD(so,&row->nread,&row->nread_length);
            ok=1;
        }
    }
    if(file && AHV_SNAPSHOT_FP_DROP(p,a[0],file))ok=0;
    return ok;
}
static int receive(void *p,const uint32_t *a,int32_t *ret,uint32_t nocancel)
{
    AhvReceiveCall row={0};unsigned slot=AHV_RECV_CAPTURE_CAPACITY;
    if(!__atomic_load_n(&frozen,__ATOMIC_ACQUIRE) && selected(p,a,&row)) {
        row.pid=AHV_SNAPSHOT_PID(p);row.version=AHV_SNAPSHOT_VERSION(p);
        row.thread=(uint32_t)(uintptr_t)AHV_THREAD_CURRENT();
        row.fd=a[0];row.requested=a[2];row.flags=a[3];row.nocancel=nocancel;
        row.begin=AHV_SNAPSHOT_TICK();
        /* Proof above dropped its fileproc. No socket lock crosses acquisition
         * of the separately held current worker or the real receive syscall. */
        ahv_thread_capture_usb(p,AHV_THREAD_CURRENT(),row.pid,row.version);
        if(acquire()) {
            if(!__atomic_load_n(&frozen,__ATOMIC_ACQUIRE)) {
                ++observed;
                if(count<AHV_RECV_CAPTURE_CAPACITY) {
                    slot=count++;row.sequence=slot+1;
                    volatile uint8_t *to=(volatile uint8_t *)&calls[slot];
                    const uint8_t *from=(const uint8_t *)&row;
                    for(unsigned i=0;i<sizeof(row);++i)to[i]=from[i];
                } else ++overflow;
            }
            unlock();
        } else __atomic_fetch_add(&contention,1,__ATOMIC_RELAXED);
    }
    int result=nocancel?AHV_RECEIVE_REAL_NOCANCEL(p,a,ret):AHV_RECEIVE_REAL(p,a,ret);
    if(slot<AHV_RECV_CAPTURE_CAPACITY) {
        uint64_t end=AHV_SNAPSHOT_TICK();
        /* errno paths may leave retval untouched. Never read it there. */
        int32_t returned=(!result && ret)?ret[0]:-1;
        if(acquire()) {
            if(!__atomic_load_n(&frozen,__ATOMIC_ACQUIRE)) {
                calls[slot].end=end;calls[slot].result=result;
                calls[slot].returned=returned;calls[slot].finished=1;
            } else __atomic_fetch_add(&late,1,__ATOMIC_RELAXED);
            unlock();
        } else __atomic_fetch_add(&contention,1,__ATOMIC_RELAXED);
    }
    return result;
}
int ahv_receive_wrapper(void *p,const uint32_t *a,int32_t *ret)
{return receive(p,a,ret,0);}
int ahv_receive_nocancel_wrapper(void *p,const uint32_t *a,int32_t *ret)
{return receive(p,a,ret,1);}
int ahv_receive_capture_freeze(void)
{
    __atomic_store_n(&frozen,1,__ATOMIC_RELEASE);
    if(!acquire())return -2;
    freeze_complete=1;unlock();return 0;
}
const AhvReceiveCall *ahv_receive_capture_record(uint32_t i)
{return freeze_complete && i<count?&calls[i]:0;}
void ahv_receive_capture_dump(AhvLogPrint log)
{
    if(!log)return;
    log("AHV_USB_RECV_BEGIN abi=1 available=%u count=%u capacity=%u observed=%u overflow=%u contention=%u late=%u scope=stock-lockdownd-loopback62078-syscall\n",
        freeze_complete,freeze_complete?count:0,AHV_RECV_CAPTURE_CAPACITY,observed,
        overflow,__atomic_load_n(&contention,__ATOMIC_RELAXED),__atomic_load_n(&late,__ATOMIC_RELAXED));
    if(freeze_complete)for(unsigned i=0;i<count;++i) {
        const AhvReceiveCall *r=&calls[i];
        log("AHV_USB_RECV sequence=%u pid=%u version=%u thread=%08x fd=%u requested=%u flags=%u nocancel=%u begin=%08x/%08x end=%08x/%08x nread_rc=%d nread_length=%d nread=%d finished=%u result=%d returned=%d\n",
            r->sequence,r->pid,r->version,r->thread,r->fd,r->requested,r->flags,r->nocancel,
            (uint32_t)(r->begin>>32),(uint32_t)r->begin,(uint32_t)(r->end>>32),(uint32_t)r->end,
            r->nread_rc,r->nread_length,r->nread,r->finished,r->result,r->returned);
    }
    log("AHV_USB_RECV_END count=%u freeze_complete=%u unfinished_is_unknown=1\n",freeze_complete?count:0,freeze_complete);
}
