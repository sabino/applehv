/* SPDX-License-Identifier: MIT; original register/table fixture, no firmware. */
#define AHV_SENSOR_SPAN_GUARD 1
#define AHV_INPUT_TRIAL_ADMISSION 1
#define AHV_INPUT_TRIAL_SENSOR_ONLY 1
#define AHV_TRIAL_SENSOR_BASE 0xc0880000u
#define AHV_TRIAL_SENSOR_BYTES 0x4230u
#define AHV_SENSOR_SPAN_GUARD_TEST 1
#include "../platform/native/pinephone-xnu-input/sensor_span_guard.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static Context c;
static uint32_t cpsr,par_lo,par_hi,l1[4096],l2[256],last_at;
static uint32_t alias_fault,alias_foreign,source_fault,source_foreign,format,ss_high;
static unsigned saved,restored,loads,printed,force_read,stale_at;
static const uint32_t table_pa=0x50900000u,small_pa=0x50910000u;
static uint32_t guard_enter(void)
{ uint32_t v=cpsr;cpsr|=0xc0u;return v; }
static void guard_leave(uint32_t v) { assert((cpsr&0xc0u)==0xc0u);cpsr=v; }
static void guard_context(Context *out) { *out=c; }
static void guard_par_read(uint32_t *lo,uint32_t *hi)
{ ++saved;*lo=par_lo;*hi=par_hi; }
static void guard_par_write(uint32_t lo,uint32_t hi)
{ ++restored;par_lo=lo;par_hi=hi; }
static uint32_t guard_at(uint32_t va)
{
    assert((cpsr&0xc0u)==0xc0u);last_at=va;
    uint32_t result;
    if(va>=0xc0880000u&&va<0xc0885000u) {
        unsigned page=(va-0xc0880000u)/4096u;
        if(source_fault==page+1u) result=0xbu;
        else if(source_foreign==page+1u) result=0x51880000u+page*4096u;
        else if(stale_at) result=0x50880000u+page*4096u;
        else if(format) result=(0x50880000u+page*4096u)|0x800u;
        else if(l1[0xc08]&0x40000u) result=0x50000202u|ss_high;
        else {
            uint32_t d=l2[0x80u+page];
            unsigned ap=((d>>7)&4u)|((d>>4)&3u);
            unsigned domain=(l1[0xc08]>>5)&15u;
            unsigned access=(c.dacr>>(domain*2u))&3u;
            if(!force_read&&(!(d&2u)||access==0u||access==2u||
               (access==1u&&(ap==0u||ap==4u)))) result=0x1bu;
            else result=(d&0xfffff000u)|0x200u;
        }
    } else if(va>=0xc0000000u&&va<0xc7400000u) {
        if(alias_fault) result=0xbu;
        else result=(va-0x70000000u)&0xfffff000u;
        if(alias_foreign) result^=0x100000u;
    } else result=1u;
    par_lo=result;par_hi=0x99aabbccu;return result;
}
static uint32_t guard_table_word(uint32_t va)
{
    /* The fixture fails immediately if code dereferences without admitting
     * this exact alias, even when another word shares its mapped page. */
    assert(last_at==va&&!alias_fault&&!alias_foreign);
    assert((cpsr&0xc0u)==0xc0u);++loads;
    uint32_t pa=va-0x70000000u;
    if(pa>=table_pa&&pa<table_pa+sizeof l1) return l1[(pa-table_pa)/4u];
    assert(pa>=small_pa&&pa<small_pa+sizeof l2);
    return l2[(pa-small_pa)/4u];
}
static void log_line(const char *fmt,...)
{ (void)fmt;assert(cpsr==0x53u);assert(par_lo==0x12345678u&&par_hi==0x76543210u);++printed; }
static void initial(unsigned small)
{
    c=(Context){table_pa|0x18u,2u,0x00c5383du,1u,0x80000000u};
    cpsr=0x53u;par_lo=0x12345678u;par_hi=0x76543210u;
    memset(l1,0,sizeof l1);memset(l2,0,sizeof l2);
    for(unsigned i=0xc00u;i<0xc10u;++i) l1[i]=0x5004040eu;
    if(small) {
        l1[0xc08]=small_pa|1u;
        for(unsigned i=0;i<5u;++i) l2[0x80u+i]=0x5088001eu+i*4096u;
    }
    alias_fault=alias_foreign=source_fault=source_foreign=format=ss_high=0;
    saved=restored=loads=printed=force_read=stale_at=0;
}
static void check(int wanted,unsigned pages)
{
    uint32_t before=cpsr;
    int rc=ahv_sensor_span_guard(before==0x53u ? log_line : 0);
    if(rc!=wanted||r.pages!=pages)
        fprintf(stderr,"rc=%d wanted=%d pages=%u wanted_pages=%u l1=%08x l2=%08x\n",
                rc,wanted,r.pages,pages,r.page[0].l1,r.page[0].l2);
    assert(rc==wanted&&r.error==wanted&&r.pages==pages);
    assert(cpsr==before&&par_lo==0x12345678u&&par_hi==0x76543210u);
    assert(saved==restored&&saved<=1u);
    assert(r.ats<=95u&&loads<=85u&&r.table_reads==loads);
    if(before==0x53u) assert(printed==pages+1u);
}
int main(void)
{
    initial(0);check(0,5);assert(loads==85u&&r.ats==90u);
    initial(1);check(0,5);assert(loads==10u&&r.ats==15u);
    initial(1);cpsr=0x13u;check(0,5); /* Incoming FIQ also restored clear. */
    initial(1);cpsr|=0x80u;check(AHV_SENSOR_SPAN_CONTEXT,0);assert(!saved&&!loads);
    initial(1);cpsr=0x52u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    initial(1);cpsr|=0x200u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    initial(1);c.mpidr|=1u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    for(unsigned bit=0;bit<32u;++bit) if((0x32180000u>>bit)&1u) {
        initial(1);c.sctlr|=1u<<bit;check(AHV_SENSOR_SPAN_CONTEXT,0);
    }
    initial(1);c.sctlr&=~1u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    initial(1);c.sctlr&=~0x800000u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    for(unsigned bit=0;bit<32u;++bit) if(bit!=1u) {
        initial(1);c.ttbcr|=1u<<bit;check(AHV_SENSOR_SPAN_CONTEXT,0);
    }
    initial(1);c.ttbr1|=0x100u;check(AHV_SENSOR_SPAN_CONTEXT,0);
    for(unsigned i=1;i<=5u;++i) {
        initial(1);source_fault=i;check(AHV_SENSOR_SPAN_AT_FAULT,i);
        initial(1);source_foreign=i;check(AHV_SENSOR_SPAN_FOREIGN,i);
    }
    initial(1);format=1;check(AHV_SENSOR_SPAN_AT_FORMAT,1);
    initial(0);ss_high=0x10000u;check(AHV_SENSOR_SPAN_AT_FORMAT,1);
    initial(0);l1[0xc08]|=1u;check(AHV_SENSOR_SPAN_EXECUTE,1);
    initial(0);l1[0xc08]|=0x10u;check(AHV_SENSOR_SPAN_EXECUTE,1);
    initial(0);l1[0xc05]^=4u;check(AHV_SENSOR_SPAN_REPEAT,1);
    initial(0);l1[0xc08]|=0x20u;check(AHV_SENSOR_SPAN_DESCRIPTOR,1);
    for(unsigned ap=0;ap<8u;++ap) if(ap==0u||ap>=4u) {
        initial(0);
        l1[0xc08]=(l1[0xc08]&~0x8c00u)|((ap&3u)<<10)|((ap&4u)<<13);
        check(AHV_SENSOR_SPAN_PERMISSION,1);
    }
    for(unsigned access=0;access<4u;++access) if(access!=1u) {
        initial(0);c.dacr=access;check(AHV_SENSOR_SPAN_PERMISSION,1);
    }
    initial(1);l1[0xc08]|=4u;check(AHV_SENSOR_SPAN_EXECUTE,1);
    initial(1);l2[0x80]|=1u;check(AHV_SENSOR_SPAN_EXECUTE,1);
    for(unsigned ap=0;ap<8u;++ap) if(ap==0u||ap>=4u) {
        initial(1);force_read=1;
        l2[0x80]=(l2[0x80]&~0x230u)|((ap&3u)<<4)|((ap&4u)<<7);
        check(AHV_SENSOR_SPAN_PERMISSION,1);
    }
    for(unsigned access=0;access<4u;++access) if(access!=1u) {
        initial(1);force_read=1;c.dacr=access;check(AHV_SENSOR_SPAN_PERMISSION,1);
    }
    initial(1);l2[0x80]&=~0xcu;check(AHV_SENSOR_SPAN_MEMORY,1);
    initial(1);l2[0x80]|=0x40u;check(AHV_SENSOR_SPAN_MEMORY,1);
    initial(0);l1[0xc08]&=~0xcu;check(AHV_SENSOR_SPAN_MEMORY,1);
    initial(0);l1[0xc08]|=0x1000u;check(AHV_SENSOR_SPAN_MEMORY,1);
    initial(1);alias_fault=1;check(AHV_SENSOR_SPAN_ALIAS,1);assert(!loads);
    initial(1);alias_foreign=1;check(AHV_SENSOR_SPAN_ALIAS,1);assert(!loads);
    initial(1);c.ttbr1=0x4fffc000u;check(AHV_SENSOR_SPAN_RANGE,1);assert(!loads);
    initial(1);c.ttbr1=0x57400000u;check(AHV_SENSOR_SPAN_RANGE,1);assert(!loads);
    initial(1);l1[0xc08]=0x57400001u;check(AHV_SENSOR_SPAN_RANGE,1);assert(loads==1u);
    initial(1);l1[0xc08]|=8u;check(AHV_SENSOR_SPAN_DESCRIPTOR,1);
    initial(1);stale_at=1;l2[0x80]=0;check(AHV_SENSOR_SPAN_DESCRIPTOR,1);
    initial(1);force_read=1;l2[0x80]=0x50880401u;check(AHV_SENSOR_SPAN_DESCRIPTOR,1);
    initial(1);force_read=1;l1[0xc08]=0x5080040eu;check(AHV_SENSOR_SPAN_DESCRIPTOR,1);
    /* Stale successful ATS must not make a foreign current PTE acceptable. */
    initial(1);l2[0x80]^=0x100000u;stale_at=1;check(AHV_SENSOR_SPAN_FOREIGN,1);
    puts("SYNTHETIC_SENSOR_SPAN_GUARD_PASS");return 0;
}
