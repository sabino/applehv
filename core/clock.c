/* SPDX-License-Identifier: MIT */
#include "applehv/core.h"
#include <string.h>
void ahv_clock_init(ahv_clock *c) {memset(c,0,sizeof(*c));}
ahv_status ahv_clock_schedule(ahv_clock *c,uint64_t at,uint32_t kind,uint32_t payload) {
    if(!c) return AHV_INVALID;
    if(at<c->now_ns) return AHV_TIME;
    if(c->count==AHV_MAX_EVENTS || c->next_sequence==UINT64_MAX) return AHV_CAPACITY;
    ahv_event e={at,c->next_sequence++,kind,payload};
    size_t i=c->count++;
    while(i && c->events[i-1].at_ns>at) {c->events[i]=c->events[i-1]; i--;}
    c->events[i]=e; return AHV_OK;
}
ahv_status ahv_clock_next(ahv_clock *c,uint64_t until,ahv_event *e,bool *found) {
    if(!c || !e || !found) return AHV_INVALID;
    *found=false;
    if(until<c->now_ns) return AHV_TIME;
    if(c->count && c->events[0].at_ns<=until) {
        *e=c->events[0]; *found=true; c->now_ns=e->at_ns;
        c->count--;memmove(c->events,c->events+1,c->count*sizeof(c->events[0]));
    } else c->now_ns=until;
    return AHV_OK;
}
