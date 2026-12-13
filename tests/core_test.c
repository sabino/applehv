/* SPDX-License-Identifier: MIT */
#include "applehv/core.h"
#include <stdio.h>
#include <string.h>
static unsigned checks=0;
#define CHECK(x) do {checks++;if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static uint64_t trace_count;
static void trace(void *o,const ahv_access *a) {(void)o;(void)a;trace_count++;}
int main(void) {
    uint8_t memory[32]={0};ahv_bus b;ahv_bus_init(&b,trace,NULL);
    ahv_region r={.base=0x1000,.size=32,.name="ram",.ram=memory};uint64_t v=0;
    CHECK(ahv_bus_map(&b,r)==AHV_OK);CHECK(ahv_bus_map(&b,r)==AHV_OVERLAP);
    CHECK(ahv_bus_write(&b,0x1000,4,0x12345678)==AHV_OK);
    CHECK(memory[0]==0x78 && memory[3]==0x12);
    CHECK(ahv_bus_read(&b,0x1000,4,&v)==AHV_OK && v==0x12345678);
    CHECK(ahv_bus_read(&b,0x1001,4,&v)==AHV_ALIGNMENT);
    CHECK(ahv_bus_read(&b,0x1000,3,&v)==AHV_WIDTH);
    CHECK(ahv_bus_read(&b,0x2000,4,&v)==AHV_UNMAPPED);
    CHECK(ahv_bus_read(&b,UINT64_MAX,8,&v)==AHV_BOUNDS);
    CHECK(ahv_bus_write(&b,0x1018,8,UINT64_MAX)==AHV_OK);
    CHECK(ahv_bus_read(&b,0x1018,8,&v)==AHV_OK && v==UINT64_MAX);
    r.base=0x2000;r.readonly=true;CHECK(ahv_bus_map(&b,r)==AHV_OK);
    CHECK(ahv_bus_write(&b,0x2000,4,1)==AHV_READ_ONLY);
    r.base=UINT64_MAX;r.size=2;CHECK(ahv_bus_map(&b,r)==AHV_INVALID);
    CHECK(trace_count==9);CHECK(b.sequence==trace_count);
    ahv_bus shortbus;ahv_bus_init(&shortbus,NULL,NULL);
    r=(ahv_region){.base=0,.size=5,.name="short",.ram=memory};CHECK(ahv_bus_map(&shortbus,r)==AHV_OK);
    CHECK(ahv_bus_read(&shortbus,4,4,&v)==AHV_BOUNDS);
    ahv_clock clock;ahv_clock_init(&clock);ahv_event e;bool found=false;
    CHECK(ahv_clock_schedule(&clock,20,1,1)==AHV_OK);
    CHECK(ahv_clock_schedule(&clock,10,2,2)==AHV_OK);
    CHECK(ahv_clock_schedule(&clock,10,3,3)==AHV_OK);
    CHECK(ahv_clock_next(&clock,10,&e,&found)==AHV_OK && found && e.kind==2);
    CHECK(ahv_clock_next(&clock,10,&e,&found)==AHV_OK && found && e.kind==3);
    CHECK(ahv_clock_next(&clock,15,&e,&found)==AHV_OK && !found && clock.now_ns==15);
    CHECK(ahv_clock_schedule(&clock,14,0,0)==AHV_TIME);
    CHECK(ahv_clock_next(&clock,14,&e,&found)==AHV_TIME);
    CHECK(ahv_clock_next(&clock,30,&e,&found)==AHV_OK && found && clock.now_ns==20);
    ahv_clock_init(&clock);
    for(unsigned i=0;i<AHV_MAX_EVENTS;i++) CHECK(ahv_clock_schedule(&clock,i,0,0)==AHV_OK);
    CHECK(ahv_clock_schedule(&clock,100,0,0)==AHV_CAPACITY);
    ahv_irq irq={0,0};ahv_irq_set(&irq,7,true);CHECK(!ahv_irq_asserted(&irq));
    irq.mask=1u<<7;CHECK(ahv_irq_asserted(&irq));ahv_irq_set(&irq,7,false);CHECK(!ahv_irq_asserted(&irq));
    ahv_timer t;ahv_timer_init(&t,&irq,7);
    CHECK(ahv_timer_write(&t,8,8,100)==AHV_OK);CHECK(ahv_timer_write(&t,16,4,1)==AHV_OK);
    CHECK(ahv_timer_advance(&t,99)==AHV_OK && !ahv_irq_asserted(&irq));
    CHECK(ahv_timer_advance(&t,100)==AHV_OK && ahv_irq_asserted(&irq));
    CHECK(!t.armed && t.pending);CHECK(ahv_timer_advance(&t,99)==AHV_TIME);
    CHECK(ahv_timer_write(&t,24,4,1)==AHV_OK && !ahv_irq_asserted(&irq));
    CHECK(ahv_timer_write(&t,16,4,2)==AHV_INVALID);
    CHECK(ahv_timer_read(&t,0,8,&v)==AHV_OK && v==100);
    ahv_uart uart={0};
    CHECK(ahv_uart_read(&uart,4,4,&v)==AHV_OK && v==1);
    CHECK(ahv_uart_write(&uart,0,1,0)==AHV_WIDTH);
    for(unsigned i=0;i<AHV_UART_CAPACITY;i++) CHECK(ahv_uart_write(&uart,0,4,i)==AHV_OK);
    CHECK(ahv_uart_write(&uart,0,4,1)==AHV_CAPACITY);
    CHECK(ahv_uart_read(&uart,4,4,&v)==AHV_OK && v==0);
    CHECK(strcmp(ahv_status_name(AHV_OVERLAP),"overlap")==0);
    printf("%u C contract assertions passed; no Apple firmware executed.\n",checks);return 0;
}
