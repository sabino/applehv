/* SPDX-License-Identifier: MIT */
#include "sensor_native.h"
#include <assert.h>
#include <stdio.h>

static uintptr_t mapped,result;
static unsigned map_calls,device_calls;
static uint32_t wanted=0x01c20000;
static uintptr_t map_io(uintptr_t physical,uint32_t length)
{
    assert(physical==wanted && length==4096);++map_calls;return mapped;
}
static uintptr_t map_device(uintptr_t va,uintptr_t first,uintptr_t end,uint32_t protection)
{
    assert(va==mapped && first==wanted && end==wanted+4096u && protection==3);
    ++device_calls;return result;
}
static void reset(uintptr_t va,uintptr_t end)
{ mapped=va;result=end;map_calls=device_calls=0; }

int main(void)
{
    AhvSensorMapping m={1,2};
    reset(0xc1000000,0xc1001000);
    assert(!ahv_sensor_map_page(map_io,map_device,wanted,&m));
    assert(m.address==mapped && m.device_end==result);
    assert(map_calls==1 && device_calls==1);
    /* pmap_map_bd's following VA is required; neither a status code nor a
     * callback returning the initial VA is accepted as a usable mapping. */
    const uintptr_t wrong[]={0,1,0xc1000000,0xc1000800,0xc1002000};
    for(unsigned i=0;i<sizeof(wrong)/sizeof(wrong[0]);++i) {
        reset(0xc1000000,wrong[i]);
        assert(ahv_sensor_map_page(map_io,map_device,wanted,&m)==AHV_SENSOR_NOT_READY);
        assert(m.address==mapped && m.device_end==wrong[i]);
        assert(map_calls==1 && device_calls==1);
    }
    const uintptr_t invalid[]={0,0xc1000001,UINTPTR_MAX&~(uintptr_t)4095};
    for(unsigned i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        reset(invalid[i],0);
        assert(ahv_sensor_map_page(map_io,map_device,wanted,&m)==AHV_SENSOR_NOT_READY);
        assert(m.address==mapped && !m.device_end);
        assert(map_calls==1 && !device_calls);
    }
    reset(0xc1000000,0xc1001000);
    assert(ahv_sensor_map_page(map_io,map_device,wanted+1,&m)==AHV_SENSOR_INVALID);
    assert(!m.address && !m.device_end && !map_calls && !device_calls);
    assert(ahv_sensor_map_page(map_io,map_device,0xfffff000,&m)==AHV_SENSOR_INVALID);
    assert(ahv_sensor_map_page(0,map_device,wanted,&m)==AHV_SENSOR_INVALID);
    assert(ahv_sensor_map_page(map_io,0,wanted,&m)==AHV_SENSOR_INVALID);
    assert(ahv_sensor_map_page(map_io,map_device,wanted,0)==AHV_SENSOR_INVALID);
    assert(!map_calls && !device_calls);
    puts("SYNTHETIC_SENSOR_MAPPING_PASS");return 0;
}
