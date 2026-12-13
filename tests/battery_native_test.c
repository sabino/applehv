/* SPDX-License-Identifier: MIT. Original registry/publication failure fixture. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "battery_native.h"
static uintptr_t table[2], object[2], key_object[2];
static int provider_object, boolean_object;
static void *boolean_false=&boolean_object;
static int factory_ok, attach_ok, start_ok, attached;
static unsigned allocations, attachments, starts, detaches, releases, key_releases, updates, registrations, sets;
static uint32_t values[12];
static void release(void *p)
{
    if(p==key_object) { ++key_releases;return; }
    assert(p==object && !attached);++releases;
}
static void *factory(void) { ++allocations;return factory_ok ? object : NULL; }
static int attach(void *p,void *provider)
{
    assert(p==object && provider==&provider_object && !attached);
    ++attachments;if(!attach_ok)return 0;attached=1;return 1;
}
static int start(void *p,void *provider)
{
    assert(p==object && provider==&provider_object && attached);++starts;return start_ok;
}
static void detach(void *p,void *provider)
{
    assert(p==object && provider==&provider_object && attached);++detaches;attached=0;
}
static void name(void *p,const char *s,void *plane)
{ assert(p==object && attached && !plane && !strcmp(s,"PinePhoneBattery")); }
static void *symbol(const char *s) { assert(!strcmp(s,"CapacityEstimated"));return key_object; }
static void property(void *p,void *key,void *value)
{ assert(p==object && attached && key==key_object && value==boolean_false); }
#define SETTER(n,index) static void n(void *p,uint32_t value) { assert(p==object && attached);values[index]=value;++sets; }
SETTER(external,0) SETTER(capable,1) SETTER(present,2) SETTER(charging,3)
SETTER(warning,4) SETTER(critical_level,5) SETTER(capacity,6) SETTER(maximum,7)
SETTER(amperage,8) SETTER(voltage,9)
static void update(void *p) { assert(p==object && attached);++updates; }
static void register_service(void *p,uint32_t flags)
{ assert(p==object && attached && !flags && updates==1);++registrations; }
#define AHV_NATIVE_INPUT_BINDINGS 1
#define AHV_POWER_FACTORY factory
#define AHV_POWER_ATTACH attach
#define AHV_POWER_START start
#define AHV_POWER_DETACH detach
#define AHV_POWER_RELEASE_SLOT sizeof(uintptr_t)
#define AHV_POWER_SET_NAME name
#define AHV_POWER_SYMBOL_CREATE symbol
#define AHV_POWER_SET_PROPERTY property
#define AHV_POWER_BOOLEAN_FALSE (&boolean_false)
#define AHV_POWER_EXTERNAL_CONNECTED ((uintptr_t)external)
#define AHV_POWER_EXTERNAL_CAPABLE ((uintptr_t)capable)
#define AHV_POWER_BATTERY_PRESENT ((uintptr_t)present)
#define AHV_POWER_IS_CHARGING ((uintptr_t)charging)
#define AHV_POWER_AT_WARNING ((uintptr_t)warning)
#define AHV_POWER_AT_CRITICAL ((uintptr_t)critical_level)
#define AHV_POWER_CURRENT_CAPACITY ((uintptr_t)capacity)
#define AHV_POWER_MAX_CAPACITY ((uintptr_t)maximum)
#define AHV_POWER_CAPACITY_SCALE 100
#define AHV_POWER_AMPERAGE ((uintptr_t)amperage)
#define AHV_POWER_VOLTAGE ((uintptr_t)voltage)
#define AHV_POWER_UPDATE_STATUS update
#define AHV_POWER_REGISTER_SERVICE register_service
/* Run the actual adapter using original synthetic ABI functions. */
#include "../platform/native/pinephone-xnu-input/battery_native.c"
int main(void)
{
    table[1]=(uintptr_t)release;object[0]=key_object[0]=(uintptr_t)table;
    AhvBatterySample s={.percent=37,.external=1,.capable=1,.present=1,.charging=1,
                        .millivolts=3800,.voltage_valid=1,.current_valid=1,.amperage=29};
    assert(!ahv_battery_publish(&provider_object,&s) && !releases && !sets);
    factory_ok=1;
    assert(!ahv_battery_publish(NULL,&s) && releases==1 && !attachments);
    assert(!ahv_battery_publish(&provider_object,&s) && releases==2 && !starts);
    attach_ok=1;
    assert(!ahv_battery_publish(&provider_object,&s) && releases==3 && detaches==1 && !attached && !sets);
    start_ok=1;
    assert(ahv_battery_publish(&provider_object,&s)==2 && registrations==1 && updates==1);
    assert(attachments==3 && starts==2 && allocations==5 && key_releases==1);
    assert(values[0]==1 && values[1]==1 && values[2]==1 && values[3]==1);
    assert(values[6]==37 && values[7]==100 && values[8]==29 && values[9]==3800);
    s.percent=36;s.external=s.capable=s.charging=0;s.amperage=-271;
    assert(ahv_battery_publish(&provider_object,&s)==1 && registrations==1 && updates==2);
    assert(attachments==3 && starts==2 && allocations==5 && values[6]==36 && (int32_t)values[8]==-271);
    puts("BATTERY_REGISTRY_PUBLICATION_PASS");return 0;
}
