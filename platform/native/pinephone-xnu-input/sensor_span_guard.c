/* SPDX-License-Identifier: MIT; original bounded 7E18 sensor admission. */
#include "sensor_span_guard.h"
#if !defined(AHV_SENSOR_SPAN_GUARD) || !defined(AHV_INPUT_TRIAL_ADMISSION) || AHV_INPUT_TRIAL_SENSOR_ONLY != 1
#error This guard belongs only to the admitted sensor-only trial
#endif
#if AHV_TRIAL_SENSOR_BASE != 0xc0880000u || AHV_TRIAL_SENSOR_BYTES != 0x4230u
#error This guard supports only the pinned five-page sensor wrapper
#endif

enum { RAM_BEGIN=0x50000000u, RAM_END=0x57400000u,
       LINEAR_OFFSET=0x70000000u, SENSOR_PA=0x50880000u, PAGES=5u };
typedef struct { uint32_t ttbr1,ttbcr,sctlr,dacr,mpidr; } Context;
typedef struct { uint32_t va,pa,par,l1,l2; } Page;
static struct {
    Context context;
    uint32_t cpsr,pages,ats,table_reads,table_address;
    int error;
    Page page[PAGES];
} r;

#ifdef AHV_SENSOR_SPAN_GUARD_TEST
/* Original fixtures provide CPU/register/table operations, not permissions. */
static uint32_t guard_enter(void);
static void guard_leave(uint32_t);
static void guard_context(Context *);
static void guard_par_read(uint32_t *,uint32_t *);
static void guard_par_write(uint32_t,uint32_t);
static uint32_t guard_at(uint32_t);
static uint32_t guard_table_word(uint32_t);
#else
static uint32_t guard_enter(void)
{
    uint32_t psr;
    __asm__ volatile("mrs %0,cpsr\n\tcpsid if\n\tisb" : "=r"(psr) :: "memory");
    return psr;
}
static void guard_leave(uint32_t psr)
{ __asm__ volatile("msr cpsr_c,%0\n\tisb" :: "r"(psr) : "memory"); }
static void guard_context(Context *c)
{
    __asm__ volatile("mrc p15,0,%0,c2,c0,1" : "=r"(c->ttbr1));
    __asm__ volatile("mrc p15,0,%0,c2,c0,2" : "=r"(c->ttbcr));
    __asm__ volatile("mrc p15,0,%0,c1,c0,0" : "=r"(c->sctlr));
    __asm__ volatile("mrc p15,0,%0,c3,c0,0" : "=r"(c->dacr));
    __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(c->mpidr));
}
static void guard_par_read(uint32_t *lo,uint32_t *hi)
{
    uint32_t l,h;
    __asm__ volatile("mrrc p15,0,%0,%1,c7" : "=r"(l),"=r"(h));
    *lo=l;*hi=h;
}
static void guard_par_write(uint32_t lo,uint32_t hi)
{ __asm__ volatile("mcrr p15,0,%0,%1,c7\n\tisb" :: "r"(lo),"r"(hi) : "memory"); }
static uint32_t guard_at(uint32_t va)
{
    uint32_t par;
    __asm__ volatile("mcr p15,0,%1,c7,c8,0\n\tisb\n\tmrc p15,0,%0,c7,c4,0"
                     : "=r"(par) : "r"(va) : "memory");
    return par;
}
static uint32_t guard_table_word(uint32_t va)
{ return *(const volatile uint32_t *)(uintptr_t)va; }
#endif

static int translated(uint32_t va,uint32_t expected,uint32_t *raw)
{
    uint32_t par=guard_at(va),pa;
    ++r.ats;*raw=par;
    if(par&1u) return AHV_SENSOR_SPAN_AT_FAULT;
    if(par&0x800u) return AHV_SENSOR_SPAN_AT_FORMAT; /* LPAE result */
    if(par&2u) {
        /* Short PAR SS: PA[31:24], extended PA[39:32] in [23:16],
         * PA[23:12] supplied by VA. Only our below-4GiB RAM is admitted. */
        if(par&0x00fff000u) return AHV_SENSOR_SPAN_AT_FORMAT;
        pa=(par&0xff000000u)|(va&0x00fff000u);
    } else pa=par&0xfffff000u;
    return (pa|(va&0xfffu))==expected ? 0 : AHV_SENSOR_SPAN_FOREIGN;
}
static int table_word(uint32_t pa,uint32_t *word)
{
    uint32_t raw;
    r.table_address=pa;
    if((pa&3u)||pa<RAM_BEGIN||pa>RAM_END-4u) return AHV_SENSOR_SPAN_RANGE;
    /* Never dereference a guessed table alias. ATS uses existing mappings;
     * it does not access the target data or deliver its translation fault. */
    int rc=translated(pa+LINEAR_OFFSET,pa,&raw);
    if(rc) return AHV_SENSOR_SPAN_ALIAS;
    *word=guard_table_word(pa+LINEAR_OFFSET);++r.table_reads;
    return 0;
}
static int permissions(uint32_t domain,uint32_t ap)
{
    /* Manager bypasses AP: reject it as well as no-access/reserved domains.
     * The payload includes mutable data/BSS, so privileged RW is required. */
    if(((r.context.dacr>>(domain*2u))&3u)!=1u || ap<1u || ap>3u)
        return AHV_SENSOR_SPAN_PERMISSION;
    return 0;
}
static int descriptor(Page *p)
{
    uint32_t l1pa=(r.context.ttbr1&0xffffc000u)+4u*(p->va>>20);
    int rc=table_word(l1pa,&p->l1);
    if(rc) return rc;
    if((p->l1&3u)==1u) {
        if(p->l1&4u) return AHV_SENSOR_SPAN_EXECUTE; /* coarse-table PXN */
        if(p->l1&8u) return AHV_SENSOR_SPAN_DESCRIPTOR; /* SBZ */
        rc=table_word((p->l1&0xfffffc00u)+4u*((p->va>>12)&255u),&p->l2);
        if(rc) return rc;
        if(!(p->l2&2u)) return AHV_SENSOR_SPAN_DESCRIPTOR; /* small only */
        if(p->l2&1u) return AHV_SENSOR_SPAN_EXECUTE; /* small-page XN */
        rc=permissions((p->l1>>5)&15u,((p->l2>>7)&4u)|((p->l2>>4)&3u));
        if(rc) return rc;
        /* Instruction fetch is only supported from Normal memory. Admit
         * the observed native TEX=0,C=B=1 encoding, never MMIO attributes. */
        if((p->l2&0x1ccu)!=0xcu) return AHV_SENSOR_SPAN_MEMORY;
        return (p->l2&0xfffff000u)==p->pa ? 0 : AHV_SENSOR_SPAN_FOREIGN;
    }
    /* The retained initial and prior running 7E18 snapshot use this exact
     * descriptor format. Standard sections/large pages remain unsupported. */
    if(!(p->l1&2u)||!(p->l1&0x40000u)) return AHV_SENSOR_SPAN_DESCRIPTOR;
    if(p->l1&0x11u) return AHV_SENSOR_SPAN_EXECUTE; /* PXN/XN */
    if(p->l1&0x00f001e0u) return AHV_SENSOR_SPAN_DESCRIPTOR; /* extended PA */
    rc=permissions(0u,((p->l1>>13)&4u)|((p->l1>>10)&3u));
    if(rc) return rc;
    if((p->l1&0x700cu)!=0xcu) return AHV_SENSOR_SPAN_MEMORY;
    if(((p->l1&0xff000000u)|(p->va&0x00fff000u))!=p->pa)
        return AHV_SENSOR_SPAN_FOREIGN;
    /* A supersection is sixteen identical consecutive L1 descriptors. */
    for(uint32_t i=0;i<16u;++i) {
        uint32_t word;
        rc=table_word((l1pa&~63u)+i*4u,&word);
        if(rc) return rc;
        if(word!=p->l1) return AHV_SENSOR_SPAN_REPEAT;
    }
    return 0;
}
int ahv_sensor_span_guard(void (*print)(const char *, ...))
{
    r.pages=0;r.ats=0;r.table_reads=0;r.table_address=0;
    uint32_t psr=guard_enter(),lo=0,hi=0;
    r.cpsr=psr;
    guard_context(&r.context);
    /* CPU0, IRQ-enabled little-endian ARM SVC. SCTLR bit23 (legacy XP)
     * is RES1 on A53. Support the observed N=2, EAE=0, AFE/WXN/UWXN=0
     * context with TEX remapping off; no fallback writes to repair it. */
    int rc=AHV_SENSOR_SPAN_CONTEXT;
    if((psr&0x2bfu)!=0x13u || (r.context.mpidr&0x00ffffffu) ||
       r.context.ttbcr!=2u || (r.context.sctlr&0x800001u)!=0x800001u ||
       (r.context.sctlr&0x32180000u) || (r.context.ttbr1&0x3f80u))
        goto done;
    guard_par_read(&lo,&hi);
    for(uint32_t i=0;i<PAGES;++i) {
        Page *p=&r.page[i];
        p->va=AHV_TRIAL_SENSOR_BASE+i*4096u;p->pa=SENSOR_PA+i*4096u;
        p->l1=0;p->l2=0;p->par=0;
        rc=translated(p->va,p->pa,&p->par);
        if(!rc) rc=descriptor(p);
        r.pages=i+1u;
        if(rc) break;
    }
    guard_par_write(lo,hi);
done:
    r.error=rc;guard_leave(psr);
    if(print) {
        print("AppleHV sensor span rc=%d pages=%u ats=%u reads=%u table=%08x cpsr=%08x TTBR1=%08x TTBCR=%08x SCTLR=%08x DACR=%08x MPIDR=%08x\n",
              rc,r.pages,r.ats,r.table_reads,r.table_address,r.cpsr,r.context.ttbr1,
              r.context.ttbcr,r.context.sctlr,r.context.dacr,r.context.mpidr);
        for(uint32_t i=0;i<r.pages;++i) {
            Page *p=&r.page[i];
            print("AppleHV sensor page va=%08x pa=%08x PAR=%08x L1=%08x L2=%08x\n",
                  p->va,p->pa,p->par,p->l1,p->l2);
        }
    }
    return rc;
}
