/* SPDX-License-Identifier: MIT */
#include "receive_evidence.h"
static AhvUsbReceiveActive *find(AhvUsbReceiveEvidence *s,uintptr_t key)
{
    for(unsigned i=0;i<AHV_USB_RECEIVE_EVIDENCE_ACTIVE;++i)
        if(s->active[i].key==key)return &s->active[i];
    return 0;
}
void ahv_usb_receive_prepare(AhvUsbReceiveEvidence *s,uintptr_t key,uint32_t endpoint,uint32_t requested)
{
    if(!s || s->frozen || !key || endpoint!=2)return;
    ++s->prepared;
    AhvUsbReceiveActive *a=find(s,key);
    if(a) {a->flags|=1u;return;}
    for(unsigned i=0;i<AHV_USB_RECEIVE_EVIDENCE_ACTIVE;++i)if(!s->active[i].key) {
        s->active[i]=(AhvUsbReceiveActive){key,s->prepared,endpoint,requested,0,2166136261u,0,0,0};return;
    }
    ++s->active_overflow;
}
void ahv_usb_receive_write(AhvUsbReceiveEvidence *s,uintptr_t key,uint32_t offset,const void *bytes,uint32_t n,uint32_t copied)
{
    if(!s || s->frozen || !key)return;
    AhvUsbReceiveActive *a=find(s,key);
    if(!a) {++s->unmatched_writes;return;}
    ++a->write_calls;
    if(offset!=a->source_bytes)a->flags|=2u;
    if(copied!=n)a->flags|=4u;
    if(!bytes || n>64 || n>UINT32_MAX-a->source_bytes) {a->flags|=8u;return;}
    const uint8_t *p=bytes;
    for(unsigned i=0;i<n;++i)a->fnv1a=(a->fnv1a^p[i])*16777619u;
    a->source_bytes+=n;
    if(a->source_bytes>a->requested)a->flags|=16u;
}
int ahv_usb_receive_readback_wanted(AhvUsbReceiveEvidence *s,uintptr_t key)
{return s && !s->frozen && key && find(s,key)!=0;}
void ahv_usb_receive_readback(AhvUsbReceiveEvidence *s,uintptr_t key,const void *expected,const void *actual,uint32_t n,uint32_t returned)
{
    if(!ahv_usb_receive_readback_wanted(s,key))return;
    AhvUsbReceiveActive *a=find(s,key);
    if(!expected || !actual || !n || n>64 || returned!=n || n>UINT32_MAX-a->readback_bytes) {
        a->flags|=64u;return;
    }
    const uint8_t *left=expected,*right=actual;
    for(unsigned i=0;i<n;++i)if(left[i]!=right[i])a->flags|=128u;
    a->readback_bytes+=n;
}
void ahv_usb_receive_complete(AhvUsbReceiveEvidence *s,uintptr_t key,uint32_t actual,int status,int synchronize_rc,int complete_rc)
{
    if(!s || s->frozen || !key)return;
    AhvUsbReceiveActive *a=find(s,key);
    if(!a) {++s->unmatched_completions;return;}
    ++s->completed;
    if(actual!=a->source_bytes)a->flags|=32u;
    if(s->count<AHV_USB_RECEIVE_EVIDENCE_RECORDS)
        s->records[s->count++]=(AhvUsbReceiveRecord){a->ordinal,a->endpoint,a->requested,actual,a->source_bytes,a->fnv1a,a->write_calls,a->flags,a->readback_bytes,status,synchronize_rc,complete_rc};
    else ++s->overflow;
    *a=(AhvUsbReceiveActive){0};
}
void ahv_usb_receive_freeze(AhvUsbReceiveEvidence *s)
{if(s) {s->abi_version=2;s->bytes=sizeof(*s);s->frozen=1;}}
