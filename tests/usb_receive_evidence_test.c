/* SPDX-License-Identifier: MIT */
/* Synthetic receive fragmentation, lifetime/error and freeze evidence only. */
#include "receive_evidence.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static AhvUsbReceiveEvidence evidence;
static unsigned char payload[4696];
static uint32_t fnv(const unsigned char *p,unsigned n)
{uint32_t h=2166136261u;while(n--)h=(h^*p++)*16777619u;return h;}
int main(void)
{
    for(unsigned i=0;i<sizeof(payload);++i)payload[i]=(unsigned char)(i*13u);
    ahv_usb_receive_prepare(&evidence,1,2,32768);
    for(unsigned i=0;i<sizeof(payload);i+=64) {
        unsigned n=sizeof(payload)-i;if(n>64)n=64;
        ahv_usb_receive_write(&evidence,1,i,payload+i,n,n);
        assert(ahv_usb_receive_readback_wanted(&evidence,1));
        unsigned char observed[64];memcpy(observed,payload+i,n);
        ahv_usb_receive_readback(&evidence,1,payload+i,observed,n,n);
    }
    ahv_usb_receive_complete(&evidence,1,sizeof(payload),0,0,0);
    assert(evidence.count==1 && evidence.records[0].actual==sizeof(payload));
    assert(evidence.records[0].fnv1a==fnv(payload,sizeof(payload)) && !evidence.records[0].flags);
    assert(evidence.records[0].write_calls==74 && !evidence.active[0].key);
    assert(evidence.records[0].readback_bytes==sizeof(payload));
    assert(!ahv_usb_receive_readback_wanted(&evidence,1));
    ahv_usb_receive_prepare(&evidence,1,2,16);
    ahv_usb_receive_write(&evidence,1,1,payload,16,15);
    ahv_usb_receive_complete(&evidence,1,15,-1,-2,-3);
    assert(evidence.records[1].flags==(2u|4u|32u));
    assert(evidence.records[1].status==-1 && evidence.records[1].synchronize_rc==-2 && evidence.records[1].complete_rc==-3);
    ahv_usb_receive_prepare(&evidence,1,2,64);
    ahv_usb_receive_write(&evidence,1,0,payload,64,64);
    unsigned char corrupted[64];memcpy(corrupted,payload,64);corrupted[63]^=1;
    ahv_usb_receive_readback(&evidence,1,payload,corrupted,64,64);
    ahv_usb_receive_readback(&evidence,1,payload,corrupted,64,63);
    ahv_usb_receive_complete(&evidence,1,64,0,0,0);
    assert(evidence.records[2].flags==(64u|128u) && evidence.records[2].readback_bytes==64);
    ahv_usb_receive_prepare(&evidence,2,0x82,64);assert(evidence.prepared==3);
    ahv_usb_receive_write(&evidence,999,0,payload,1,1);
    ahv_usb_receive_complete(&evidence,999,0,0,0,0);
    assert(evidence.unmatched_writes==1 && evidence.unmatched_completions==1);
    for(unsigned i=0;i<AHV_USB_RECEIVE_EVIDENCE_ACTIVE+1;++i)
        ahv_usb_receive_prepare(&evidence,100+i,2,64);
    assert(evidence.active_overflow==1);
    ahv_usb_receive_prepare(&evidence,100,2,64);assert(evidence.active[0].flags==1);
    for(unsigned i=0;i<AHV_USB_RECEIVE_EVIDENCE_ACTIVE;++i)
        ahv_usb_receive_complete(&evidence,100+i,0,-1,0,0);
    for(unsigned i=0;i<AHV_USB_RECEIVE_EVIDENCE_RECORDS;++i) {
        ahv_usb_receive_prepare(&evidence,42,2,64);
        ahv_usb_receive_complete(&evidence,42,0,-1,0,0);
    }
    assert(evidence.count==64 && evidence.completed==99 && evidence.overflow==35);
    ahv_usb_receive_freeze(&evidence);
    AhvUsbReceiveEvidence before=evidence;
    assert(!ahv_usb_receive_readback_wanted(&evidence,42));
    ahv_usb_receive_readback(&evidence,42,payload,payload,64,64);
    ahv_usb_receive_prepare(&evidence,42,2,64);
    ahv_usb_receive_write(&evidence,42,0,payload,64,64);
    ahv_usb_receive_complete(&evidence,42,64,0,0,0);
    assert(!memcmp(&evidence,&before,sizeof(evidence)));
    assert(evidence.abi_version==2 && evidence.bytes==sizeof(evidence));
    puts("SYNTHETIC_USB_RECEIVE_EVIDENCE_PASS");return 0;
}
