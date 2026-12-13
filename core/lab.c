/* SPDX-License-Identifier: MIT
 * Invented test peripherals. Do not present them as S5L8900 implementations.
 */
#include "applehv/core.h"
#include <string.h>
void ahv_irq_set(ahv_irq *i,unsigned line,bool level) {
    if(!i || line>=32) return;
    if(level) i->pending|=UINT32_C(1)<<line;
    else i->pending&=~(UINT32_C(1)<<line);
}
bool ahv_irq_asserted(const ahv_irq *i) {return i && (i->pending&i->mask)!=0;}
ahv_status ahv_uart_read(void *opaque,uint64_t off,unsigned width,uint64_t *v) {
    ahv_uart *u=opaque;
    if(width!=4) return AHV_WIDTH;
    if(off==4) *v=u->used<AHV_UART_CAPACITY ? 1 : 0;
    else if(off==8) *v=u->used;
    else return AHV_INVALID;
    return AHV_OK;
}
ahv_status ahv_uart_write(void *opaque,uint64_t off,unsigned width,uint64_t value) {
    ahv_uart *u=opaque;
    if(width!=4) return AHV_WIDTH;
    if(off!=0) return AHV_INVALID;
    if(u->used>=AHV_UART_CAPACITY) return AHV_CAPACITY;
    u->data[u->used++]=(uint8_t)value;return AHV_OK;
}
void ahv_timer_init(ahv_timer *t,ahv_irq *irq,unsigned line) {
    memset(t,0,sizeof(*t));t->irq=irq;t->line=line;ahv_irq_set(irq,line,false);
}
static void evaluate(ahv_timer *t) {
    if(t->armed && t->now_ns>=t->deadline_ns) {t->armed=false;t->pending=true;}
    ahv_irq_set(t->irq,t->line,t->pending);
}
ahv_status ahv_timer_advance(ahv_timer *t,uint64_t now) {
    if(now<t->now_ns) return AHV_TIME;
    t->now_ns=now;evaluate(t);return AHV_OK;
}
ahv_status ahv_timer_read(void *opaque,uint64_t off,unsigned width,uint64_t *v) {
    ahv_timer *t=opaque;
    if((off==0 || off==8) && width==8) *v=off==0 ? t->now_ns : t->deadline_ns;
    else if(off==16 && width==4) *v=t->armed;
    else if(off==24 && width==4) *v=t->pending;
    else return AHV_INVALID;
    return AHV_OK;
}
ahv_status ahv_timer_write(void *opaque,uint64_t off,unsigned width,uint64_t v) {
    ahv_timer *t=opaque;
    if(off==8 && width==8) t->deadline_ns=v;
    else if(off==16 && width==4 && v<=1) t->armed=v!=0;
    else if(off==24 && width==4 && v<=1) {if(v) t->pending=false;}
    else return AHV_INVALID;
    evaluate(t);return AHV_OK;
}
