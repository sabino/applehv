/* SPDX-License-Identifier: MIT */
#include "applehv/core.h"
#include <inttypes.h>
#include <stdio.h>
static void trace(void *opaque,const ahv_access *a) {
    (void)opaque;
    printf("{\"schema\":1,\"synthetic\":true,\"sequence\":%" PRIu64
           ",\"operation\":\"%s\",\"region\":\"%s\",\"address\":%" PRIu64
           ",\"width\":%u,\"value\":%" PRIu64 ",\"status\":\"%s\"}\n",
           a->sequence,a->write?"write":"read",a->region,a->address,a->width,a->value,
           ahv_status_name(a->status));
}
#define REQUIRE(x) do {if(!(x)) {fprintf(stderr,"lab failed at line %d\n",__LINE__);return 1;}}while(0)
int main(void) {
    ahv_bus bus; ahv_uart uart={0};ahv_irq irq={0,UINT32_MAX};ahv_timer timer;
    ahv_bus_init(&bus,trace,NULL);ahv_timer_init(&timer,&irq,7);
    ahv_region ur={.base=0x10000000,.size=0x1000,.name="lab-uart",.opaque=&uart,
                   .read=ahv_uart_read,.write=ahv_uart_write};
    ahv_region tr={.base=0x10001000,.size=0x1000,.name="lab-timer",.opaque=&timer,
                   .read=ahv_timer_read,.write=ahv_timer_write};
    REQUIRE(ahv_bus_map(&bus,ur)==AHV_OK);REQUIRE(ahv_bus_map(&bus,tr)==AHV_OK);
    const char *s="AppleHV lab\n";
    for(;*s;s++) REQUIRE(ahv_bus_write(&bus,ur.base,4,(unsigned char)*s)==AHV_OK);
    REQUIRE(ahv_bus_write(&bus,tr.base+8,8,1000)==AHV_OK);
    REQUIRE(ahv_bus_write(&bus,tr.base+16,4,1)==AHV_OK);
    REQUIRE(ahv_timer_advance(&timer,999)==AHV_OK);REQUIRE(!ahv_irq_asserted(&irq));
    REQUIRE(ahv_timer_advance(&timer,1000)==AHV_OK);REQUIRE(ahv_irq_asserted(&irq));
    uint64_t value=0;REQUIRE(ahv_bus_read(&bus,tr.base+24,4,&value)==AHV_OK && value==1);
    REQUIRE(ahv_bus_write(&bus,tr.base+24,4,1)==AHV_OK);REQUIRE(!ahv_irq_asserted(&irq));
    puts("{\"result\":\"SYNTHETIC_LAB_PASS\",\"apple_firmware_executed\":false}");return 0;
}
