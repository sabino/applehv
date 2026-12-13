/* SPDX-License-Identifier: MIT; original tables, no Apple/phone execution. */
#include "../platform/native/pinephone-xnu-input/sensor_span_guard.h"
#define L1 ((volatile uint32_t *)0x50900000u)
#define L2 ((volatile uint32_t *)0x50910000u)
void sensor_span_fixture_enable(uint32_t);
void sensor_span_fixture_sync(void);
int sensor_span_fixture_call(void);
static void print(const char *p)
{ while(*p) *(volatile uint32_t *)0x09000000u=(unsigned char)*p++; }
static void require(int valid)
{
    if(!valid) {
        print("SENSOR_SPAN_CPU_FAIL\n");
        for(;;) __asm__ volatile("wfi");
    }
}
static uint32_t psr(void)
{ uint32_t v;__asm__ volatile("mrs %0,cpsr":"=r"(v));return v; }
static void check(int expected)
{
    uint32_t before=psr(),lo,hi;
    __asm__ volatile("mcrr p15,0,%0,%1,c7"::"r"(0x12345678u),"r"(0x76543210u));
    /* Reserved bits can read back as RES0: preserve what the CPU returns. */
    uint32_t saved_lo,saved_hi;
    __asm__ volatile("mrrc p15,0,%0,%1,c7":"=r"(saved_lo),"=r"(saved_hi));
    require(sensor_span_fixture_call()==expected);
    __asm__ volatile("mrrc p15,0,%0,%1,c7":"=r"(lo),"=r"(hi));
    require(lo==saved_lo&&hi==saved_hi&&(psr()&0x3ffu)==(before&0x3ffu));
}
static void small(void)
{
    /* Standard sections exist only as table aliases in this fixture.
     * The sensor span itself is an admitted coarse+small mapping. */
    for(unsigned i=0xc00u;i<0xc10u;++i) L1[i]=((i-0x700u)<<20)|0x40eu;
    L1[0xc08]=0x50910001u;
    for(unsigned i=0;i<256u;++i) L2[i]=0;
    for(unsigned i=0;i<5u;++i) L2[0x80u+i]=0x5088001eu+i*4096u;
    sensor_span_fixture_sync();
}
void sensor_span_cpu_main(void)
{
    for(unsigned i=0;i<4096u;++i) L1[i]=0;
    for(unsigned i=0x400u;i<0x580u;++i) L1[i]=(i<<20)|0x40eu;
    L1[0x90]=0x09000402u;
    for(unsigned i=0xc00u;i<0xc10u;++i) L1[i]=0x5004040eu;
    sensor_span_fixture_enable(0x50900018u);
    check(0);print("REAL_ATS_SUPERSECTION_PASS\n");
    L1[0xc05]^=4u;sensor_span_fixture_sync();
    check(AHV_SENSOR_SPAN_REPEAT);L1[0xc05]^=4u;
    sensor_span_fixture_sync();print("REAL_ATS_REPEAT_REJECTION_PASS\n");
    small();check(0);print("REAL_ATS_SMALL_PAGE_PASS\n");
    L2[0x84]|=1u;sensor_span_fixture_sync();
    check(AHV_SENSOR_SPAN_EXECUTE);L2[0x84]&=~1u;
    sensor_span_fixture_sync();print("REAL_ATS_LAST_PAGE_XN_REJECTION_PASS\n");
    L1[0xc08]|=4u;sensor_span_fixture_sync();
    check(AHV_SENSOR_SPAN_EXECUTE);L1[0xc08]&=~4u;
    sensor_span_fixture_sync();print("REAL_ATS_PXN_REJECTION_PASS\n");
    L2[0x84]=0;sensor_span_fixture_sync();check(AHV_SENSOR_SPAN_AT_FAULT);
    L2[0x84]=0x5088401eu;sensor_span_fixture_sync();
    print("REAL_ATS_LAST_PAGE_FAULT_PASS\n");
    L2[0x80]=0x5188001eu;sensor_span_fixture_sync();check(AHV_SENSOR_SPAN_FOREIGN);
    L2[0x80]=0x5088001eu;sensor_span_fixture_sync();
    print("REAL_ATS_FOREIGN_PA_REJECTION_PASS\n");
    L1[0xc09]=0;sensor_span_fixture_sync();check(AHV_SENSOR_SPAN_ALIAS);
    L1[0xc09]=0x5090040eu;sensor_span_fixture_sync();
    print("REAL_ATS_ALIAS_FAULT_BEFORE_DEREFERENCE_PASS\n");
    L2[0x80]=0x5088021eu;sensor_span_fixture_sync();check(AHV_SENSOR_SPAN_PERMISSION);
    L2[0x80]=0x5088001eu;sensor_span_fixture_sync();
    print("REAL_ATS_READONLY_BSS_REJECTION_PASS\n");
    L2[0x80]&=~0xcu;sensor_span_fixture_sync();check(AHV_SENSOR_SPAN_MEMORY);
    L2[0x80]|=0xcu;sensor_span_fixture_sync();
    print("REAL_ATS_MMIO_ATTRIBUTE_REJECTION_PASS\n");
    __asm__ volatile("cpsid i");check(AHV_SENSOR_SPAN_CONTEXT);__asm__ volatile("cpsie i");
    print("REAL_IRQ_FIQ_PAR64_R9_RESTORATION_PASS\n");
    print("QEMU_TCG_ORIGINAL_SENSOR_SPAN_GUARD_PASS\n");
    for(;;) __asm__ volatile("wfi");
}
