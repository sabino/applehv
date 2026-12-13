/* SPDX-License-Identifier: MIT */
#include "camera_gate0.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t reg[0x1000/4], original[0x1000/4];
    uint8_t pmic[256], pmic_original[256], bytes[8];
    uint64_t time;
    unsigned writes, pmic_writes, fail_at, fail_restore, delay_fail;
    unsigned active, bits, word, receive, count, last_reg, reads;
    unsigned nack, stuck_clock, wrong_id, delays[3], bad_mmio_read;
    unsigned pmic_reads, fail_read, analog_selector_writes, analog_transitions;
} Fake;
static unsigned released(Fake *f, unsigned pin)
{
    return !(f->reg[0x894/4] & (7u << ((pin-8)*4)));
}
static uint32_t read32(void *p, uint32_t off)
{
    Fake *f=p; uint32_t value=f->reg[off/4];
    if (off==0x134 && f->bad_mmio_read) value^=0x8000;
    if (off==0x8a0) {
        if (released(f,12) && !f->stuck_clock) value |= 1u<<12;
        else value &= ~(1u<<12);
        if (released(f,13)) {
            unsigned high=1;
            if (f->active && f->bits && !(f->bits%9) && f->receive!=1)
                high=f->nack;
            if (f->active && f->receive==1 && f->bits>=1 && f->bits<=8) {
                uint8_t data=f->wrong_id ? 0 : f->last_reg==0x0a ? 0x56 : 0x40;
                high=!!(data & (0x80u >> (f->bits-1)));
            }
            if (high) value|=1u<<13; else value&=~(1u<<13);
        }
    }
    return value;
}
static void write32(void *p,uint32_t off,uint32_t v)
{
    Fake *f=p; ++f->writes;
    assert(off==0x134 || off==0x848 || off==0x858 || off==0x86c ||
           off==0x87c || off==0x890 || off==0x894 || off==0x898 || off==0x8a0);
    unsigned old_scl=released(f,12), old_sda=released(f,13);
    f->reg[off/4]=v;
    unsigned scl=released(f,12), sda=released(f,13);
    if (off!=0x894) return;
    if (scl && old_sda && !sda) {
        f->active=1;f->bits=0;f->word=0;f->count=0;f->receive=0;
    } else if (scl && !old_sda && sda) {
        f->active=0;
    }
    if (!old_scl && scl && f->active) {
        ++f->bits;
        if (!f->receive && f->bits%9) f->word=(f->word<<1)|sda;
        if (!f->receive && !(f->bits%9)) {
            assert(f->count<8);f->bytes[f->count++]=(uint8_t)f->word;
            if (f->count==3) f->last_reg=f->word;
            if (f->count==1 && f->word==0x79) f->receive=2;
            f->word=0;
        } else if (f->receive==2) { f->receive=1;f->bits=1; }
    }
}
static int pmic_read(void *p,uint8_t reg,uint8_t *v)
{
    Fake *f=p;
    if (++f->pmic_reads==f->fail_read) return 0;
    *v=f->pmic[reg];return 1;
}
static int pmic_write(void *p,uint8_t reg,uint8_t v)
{
    Fake *f=p;++f->pmic_writes;
    if (reg == 0x17) ++f->analog_selector_writes;
    if (reg == 0x12 && ((f->pmic[reg] ^ v) & 0x20)) ++f->analog_transitions;
    assert(reg==0x28 || reg==0x17 || reg==0x1b || reg==0x12 || reg==0x13);
    if (f->pmic_writes==f->fail_at || (f->fail_restore && f->pmic_writes>5)) return 0;
    f->pmic[reg]=v;return 1;
}
static uint64_t counter(void *p) { Fake *f=p; return f->time+=24; }
static int delay(void *p,uint32_t ticks)
{
    Fake *f=p;f->time+=ticks;
    if (ticks==120000) ++f->delays[0];
    if (ticks==24000) ++f->delays[1];
    if (ticks==480000) ++f->delays[2];
    return !f->delay_fail;
}
static void init(Fake *f)
{
    memset(f,0,sizeof(*f));f->reg[0x134/4]=0xa5430000;
    /* Input pull-ups are real externally; model their initial data values. */
    f->reg[0x8a0/4]=(1u<<12)|(1u<<13);
    f->pmic[0x12]=0xc0;f->pmic[0x13]=0xc0;
    f->pmic[0x28]=0x80;f->pmic[0x17]=0x80;f->pmic[0x1b]=0x80;
    memcpy(f->original,f->reg,sizeof(f->reg));
    memcpy(f->pmic_original,f->pmic,sizeof(f->pmic));
}
static int run(Fake *f,AhvCameraResult *r)
{
    AhvCameraIO io={f,read32,write32,pmic_read,pmic_write,counter,delay};
    return ahv_camera_gate0(&io,r);
}
static int powered_operation(const AhvCameraIO *io,void *context)
{
    Fake *f=io->context;assert(context==f);++f->reads;
    assert(!ahv_camera_write_register(io,0x3503,0x03));
    assert(f->count==4 && f->bytes[0]==0x78 && f->bytes[1]==0x35 &&
           f->bytes[2]==0x03 && f->bytes[3]==0x03);
    return AHV_CAMERA_TIMEOUT;
}
static void preserved(Fake *f,AhvCameraResult *r)
{
    assert(r->restored && !r->restore_error);
    assert(!memcmp(f->pmic_original,f->pmic,sizeof(f->pmic)));
    /* Ignore input data latch: physically sampled high, never driven high. */
    f->reg[0x8a0/4]|=(1u<<12)|(1u<<13);
    assert(!memcmp(f->original,f->reg,sizeof(f->reg)));
}
int main(void)
{
    Fake f;AhvCameraResult r;
    init(&f);assert(run(&f,&r)==0);assert(r.id_high==0x56 && r.id_low==0x40);
    assert(f.delays[0] && f.delays[1] && f.delays[2]);preserved(&f,&r);
    init(&f);f.nack=1;assert(run(&f,&r)==AHV_CAMERA_NACK);preserved(&f,&r);
    init(&f);f.stuck_clock=1;assert(run(&f,&r)==AHV_CAMERA_TIMEOUT);
    /* The stuck external SCL is not a restoration-register failure. */
    assert(!memcmp(f.pmic_original,f.pmic,sizeof(f.pmic)));
    init(&f);f.wrong_id=1;assert(run(&f,&r)==AHV_CAMERA_ID);preserved(&f,&r);
    for (unsigned n=1;n<=5;++n) {
        init(&f);f.fail_at=n;assert(run(&f,&r)==AHV_CAMERA_POWER);preserved(&f,&r);
    }
    init(&f);f.delay_fail=1;assert(run(&f,&r)==AHV_CAMERA_TIMEOUT);preserved(&f,&r);
    init(&f);f.fail_restore=1;assert(run(&f,&r)==AHV_CAMERA_RESTORE);assert(!r.restored);
    init(&f);f.pmic[0x13]|=0x20;assert(run(&f,&r)==AHV_CAMERA_POWER);assert(!f.writes && !f.pmic_writes);
    init(&f);AhvCameraIO io={&f,read32,write32,pmic_read,pmic_write,counter,delay};
    assert(ahv_camera_powered_run(&io,&r,1,powered_operation,&f)==AHV_CAMERA_TIMEOUT);
    assert(f.reads==1);preserved(&f,&r);
    init(&f);f.pmic[0x12]|=4;
    assert(ahv_camera_powered_run(&io,&r,1,powered_operation,&f)==AHV_CAMERA_POWER);
    assert(!f.writes && !f.pmic_writes && !f.reads);
    init(&f);AhvCameraPower power={0};
    assert(!ahv_camera_power_begin(&power,&io,1));
    assert(power.active && !power.result.restored && power.result.id_high==0x56 &&
           power.result.id_low==0x40 && (f.pmic[0x12]&0x24)==0x24);
    unsigned writes=f.writes,pmic_writes=f.pmic_writes;
    assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_ARGUMENT);
    assert(power.active && f.writes==writes && f.pmic_writes==pmic_writes);
    assert(!ahv_camera_power_end(&power));assert(!power.active);
    preserved(&f,&power.result);writes=f.writes;pmic_writes=f.pmic_writes;
    assert(!ahv_camera_power_end(&power));
    assert(f.writes==writes && f.pmic_writes==pmic_writes);
    /* A transient RSB transfer must be retried with genuine readback, while
     * permanent PMIC/MMIO failure retains ownership and blocks a new begin. */
    for (unsigned n=6;n<=10;++n) {
        init(&f);f.fail_at=n;power=(AhvCameraPower){0};
        assert(!ahv_camera_power_begin(&power,&io,1));
        assert(!ahv_camera_power_end(&power));
        assert(!power.active && !power.result.restore_pmic_mask &&
               !power.result.restore_mmio_mask);
        preserved(&f,&power.result);
    }
    init(&f);power=(AhvCameraPower){0};
    assert(!ahv_camera_power_begin(&power,&io,1));f.fail_restore=1;
    assert(ahv_camera_power_end(&power)==AHV_CAMERA_RESTORE);
    assert(power.active && !power.result.restored && power.result.restore_pmic_mask==31);
    assert(f.pmic_writes==20); /* five setup + five bounded three-attempt restores */
    assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_ARGUMENT);
    f.fail_restore=0;assert(!ahv_camera_power_end(&power));
    assert(!power.active);preserved(&f,&power.result);
    init(&f);power=(AhvCameraPower){0};
    assert(!ahv_camera_power_begin(&power,&io,1));f.bad_mmio_read=1;
    assert(ahv_camera_power_end(&power)==AHV_CAMERA_RESTORE);
    assert(power.active && power.result.restore_mmio_mask==1 &&
           !power.result.restore_pmic_mask);
    f.bad_mmio_read=0;assert(!ahv_camera_power_end(&power));
    preserved(&f,&power.result);
    /* A failed Camera open before acquiring hardware must remain a Camera
     * error, while harmless shutdown cleanup does no writes and succeeds. */
    for (unsigned n=1;n<=5;++n) {
        init(&f);power=(AhvCameraPower){0};f.fail_read=n;
        assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_POWER);
        assert(!power.active && power.result.power_rejection==AHV_CAMERA_POWER_REJECT_READ);
        assert(power.result.pmic_read_mask==(1u<<(n-1))-1u);
        unsigned reads=f.pmic_reads;
        assert(!ahv_camera_power_cleanup(&power));
        assert(power.result.error==AHV_CAMERA_POWER && !power.result.restore_error);
        assert(!f.writes && !f.pmic_writes && f.pmic_reads==reads);
    }
    init(&f);power=(AhvCameraPower){0};f.pmic[0x12]|=4;
    assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_POWER);
    assert(power.result.pmic_read_mask==31 && power.result.power_rejection==AHV_CAMERA_POWER_REJECT_ENABLED);
    assert(!ahv_camera_power_cleanup(&power));
    assert(power.result.error==AHV_CAMERA_POWER && !f.writes && !f.pmic_writes);
    init(&f);power=(AhvCameraPower){0};f.pmic[0x13]|=0x20;
    assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_POWER);
    assert(power.result.pmic_read_mask==31 && power.result.power_rejection==AHV_CAMERA_POWER_REJECT_VOLTAGE);
    assert(!ahv_camera_power_cleanup(&power));
    assert(power.result.error==AHV_CAMERA_POWER && !f.writes && !f.pmic_writes);
    /* Failure after acquiring hardware still retains ownership and blocks
     * shutdown until a genuinely successful masked restoration. */
    init(&f);power=(AhvCameraPower){0};f.nack=1;f.fail_restore=1;
    assert(ahv_camera_power_begin(&power,&io,1)==AHV_CAMERA_RESTORE);
    assert(power.active && power.result.error==AHV_CAMERA_NACK);
    assert(ahv_camera_power_cleanup(&power)==AHV_CAMERA_RESTORE);
    assert(power.active && power.result.restore_pmic_mask==31);
    f.fail_restore=0;assert(!ahv_camera_power_cleanup(&power));
    assert(!power.active && power.result.error==AHV_CAMERA_NACK);
    preserved(&f,&power.result);
    assert(ahv_camera_power_cleanup(NULL)==AHV_CAMERA_ARGUMENT);
    /* Tow-Boot's observed I/O=1.8 V and analog=2.8 V are already on.
     * Adopt analog without touching its voltage or toggling its enable,
     * retain digital-off preflight, and restore the inherited live rail. */
    init(&f);power=(AhvCameraPower){0};
    f.pmic[0x28]=0x0b;f.pmic[0x17]=0x15;f.pmic[0x1b]=0;
    f.pmic[0x12]=0xf9;f.pmic[0x13]=0xec;
    memcpy(f.pmic_original,f.pmic,sizeof(f.pmic));
    assert(!ahv_camera_power_begin(&power,&io,AHV_CAMERA_ADOPT_ANALOG));
    assert(power.active && power.result.id_high==0x56 && power.result.id_low==0x40);
    assert(!f.analog_selector_writes && !f.analog_transitions && f.pmic_writes==2);
    assert(!ahv_camera_power_end(&power));preserved(&f,&power.result);
    assert(!f.analog_selector_writes && !f.analog_transitions);
    /* The single SD/U-Boot snapshot has analog and digital off, with the
     * digital selector already at 1.8 V. The same 7E18 policy must work in
     * both observed states and leave every unrelated GPIO/PMIC field alone. */
    for (unsigned sd=0;sd<2;++sd) {
        init(&f);power=(AhvCameraPower){0};
        f.pmic[0x28]=0x0b;f.pmic[0x17]=0x15;f.pmic[0x1b]=sd?0x16:0;
        f.pmic[0x12]=sd?0xd9:0xf9;f.pmic[0x13]=sd?0xe8:0xec;
        f.pmic[0x21]=sd?0xb6:0xbc; /* unowned CPU supply */
        f.pmic[0x18]=sd?0x1a:0x0b; /* unowned DLDO4 */
        f.reg[0x134/4]=0;
        f.reg[0x86c/4]=sd?0x77777777u:0x77777177u;
        f.reg[0x874/4]=sd?0x77777777u:0x77711177u;
        f.reg[0x87c/4]=sd?0:0x000c0000u;
        memcpy(f.original,f.reg,sizeof(f.reg));
        memcpy(f.pmic_original,f.pmic,sizeof(f.pmic));
        assert(!ahv_camera_power_begin(&power,&io,AHV_CAMERA_ADOPT_ANALOG));
        assert(power.result.id_high==0x56 && power.result.id_low==0x40);
        assert(f.pmic_writes==(sd?1u:2u) && !f.analog_selector_writes);
        assert(f.analog_transitions==(sd?1u:0u));
        assert((f.reg[0x86c/4]&~(7u<<12))==(f.original[0x86c/4]&~(7u<<12)));
        assert(f.reg[0x874/4]==f.original[0x874/4]);
        assert((f.reg[0x87c/4]&~8u)==(f.original[0x87c/4]&~8u));
        assert(f.pmic[0x21]==f.pmic_original[0x21] && f.pmic[0x18]==f.pmic_original[0x18]);
        assert(!ahv_camera_power_end(&power));preserved(&f,&power.result);
        assert(f.analog_transitions==(sd?2u:0u));
    }
    for (unsigned n=0;n<3;++n) {
        init(&f);power=(AhvCameraPower){0};
        f.pmic[0x28]=11;f.pmic[0x17]=21;f.pmic[0x12]=0xe0;f.pmic[0x13]=0xe0;
        if (n==0) f.pmic[0x17]=20; /* wrong live analog voltage */
        if (n==1) f.pmic[0x28]=10; /* wrong live shared I/O voltage */
        if (n==2) { f.pmic[0x12]|=4;f.pmic[0x1b]=22; } /* digital already on */
        assert(ahv_camera_power_begin(&power,&io,AHV_CAMERA_ADOPT_ANALOG)==AHV_CAMERA_POWER);
        assert(!power.active && !f.writes && !f.pmic_writes);
        assert(!ahv_camera_power_cleanup(&power));
    }
    assert(ahv_camera_gate0(NULL,&r)==AHV_CAMERA_ARGUMENT);
    puts("CAMERA_GATE0_SYNTHETIC_PASS");return 0;
}
