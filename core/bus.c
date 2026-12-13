/* SPDX-License-Identifier: MIT */
#include "applehv/core.h"
#include <string.h>
const char *ahv_status_name(ahv_status s) {
    static const char *const names[]={"ok","unmapped","bounds","alignment","width",
        "read-only","overlap","capacity","invalid","time"};
    return (unsigned)s < sizeof(names)/sizeof(names[0]) ? names[s] : "unknown";
}
void ahv_bus_init(ahv_bus *b, ahv_trace_fn fn, void *opaque) {
    memset(b,0,sizeof(*b)); b->trace=fn; b->trace_opaque=opaque;
}
ahv_status ahv_bus_map(ahv_bus *b, ahv_region r) {
    if (!b || !r.name || !r.size || r.size-1 > UINT64_MAX-r.base) return AHV_INVALID;
    if (!r.ram && !r.read && !r.write) return AHV_INVALID;
    if (r.ram && r.size > SIZE_MAX) return AHV_INVALID;
    for(size_t i=0;i<b->count;i++) {
        const ahv_region *p=&b->regions[i];
        if (r.base <= p->base+p->size-1 && p->base <= r.base+r.size-1) return AHV_OVERLAP;
    }
    if(b->count==AHV_MAX_REGIONS) return AHV_CAPACITY;
    b->regions[b->count++]=r; return AHV_OK;
}
static ahv_status access_bus(ahv_bus *b,uint64_t addr,unsigned width,uint64_t *v,bool write) {
    if(!b || !v) return AHV_INVALID;
    ahv_status status=AHV_UNMAPPED;
    const char *name="unmapped";
    if(width!=1 && width!=2 && width!=4 && width!=8) { status=AHV_WIDTH; goto done; }
    if((uint64_t)(width-1)>UINT64_MAX-addr) {status=AHV_BOUNDS;goto done;}
    if(addr % width) {status=AHV_ALIGNMENT;goto done;}
    for(size_t i=0;i<b->count;i++) {
        ahv_region *r=&b->regions[i];
        if(addr<r->base || addr-r->base>=r->size) continue;
        name=r->name; uint64_t off=addr-r->base;
        if(width>r->size-off) {status=AHV_BOUNDS;break;}
        if(write && r->readonly) {status=AHV_READ_ONLY;break;}
        if(r->ram) {
            if(write) for(unsigned n=0;n<width;n++) r->ram[(size_t)off+n]=(uint8_t)(*v>>(8*n));
            else { *v=0; for(unsigned n=0;n<width;n++) *v|=(uint64_t)r->ram[(size_t)off+n]<<(8*n); }
            status=AHV_OK;
        } else if(write) status=r->write ? r->write(r->opaque,off,width,*v) : AHV_READ_ONLY;
        else status=r->read ? r->read(r->opaque,off,width,v) : AHV_INVALID;
        break;
    }
done:
    if(!write && status!=AHV_OK) *v=0;
    if(b->trace) {
        ahv_access a={b->sequence,addr,*v,width,write,name,status};
        b->trace(b->trace_opaque,&a);
    }
    b->sequence++; return status;
}
ahv_status ahv_bus_read(ahv_bus *b,uint64_t a,unsigned w,uint64_t *v) {
    if(v) *v=0;
    return access_bus(b,a,w,v,false);
}
ahv_status ahv_bus_write(ahv_bus *b,uint64_t a,unsigned w,uint64_t v) {
    return access_bus(b,a,w,&v,true);
}
