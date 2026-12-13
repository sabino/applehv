/* SPDX-License-Identifier: MIT */
#include "a64_twi1.h"
#include "mpu6050.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t regs[3][1024];
    uint64_t ticks;
    unsigned reads,writes,enters,leaves,depth,phase,received,stops;
    unsigned fail_read,fail_write,apply_failed_write,nack,hold_flag,hold_stop;
    unsigned frozen;
    uint8_t bytes[16];
} Model;
static int rd(void *p,unsigned region,uint32_t off,uint32_t *out)
{
    Model *m=p; assert(m->depth==1 && region<3 && !(off&3) && off<4096);
    if(++m->reads==m->fail_read) return -81;
    *out=m->regs[region][off/4];
    if(region==AHV_TWI1_CONTROLLER && off==8 && m->phase>=5)
        *out=m->bytes[m->received++];
    return 0;
}
static int wr(void *p,unsigned region,uint32_t off,uint32_t value)
{
    Model *m=p; assert(m->depth==1 && region<3 && !(off&3) && off<4096);
    unsigned failure=++m->writes==m->fail_write;
    if(failure && !m->apply_failed_write) return -82;
    m->regs[region][off/4]=value;
    if(region==AHV_TWI1_CONTROLLER && off==0x0c) {
        assert(!(value&128));
        if(value&16) {
            ++m->stops;
            if(!m->hold_stop) {
                m->phase=0; m->regs[region][off/4]=64|(value&~0xfcu);
                m->regs[region][0x10/4]=0xf8;
            }
        } else if(value&32) {
            m->regs[region][0x10/4]=m->phase ? 0x10 : 0x08;
            m->phase=m->phase ? 4 : 1;
            m->received=0;
            m->regs[region][off/4]=64|(value&~0xfcu)|(m->hold_flag?0:8);
        } else if(value&8) {
            uint32_t state;
            if(m->phase==1) { state=m->nack?0x20:0x18; m->phase=2; }
            else if(m->phase==2) { state=0x28; m->phase=3; }
            else if(m->phase==4) { state=0x40; m->phase=5; }
            else if(m->phase>=5) { state=(value&4)?0x50:0x58; }
            else { state=0x28; }
            m->regs[region][0x10/4]=state;
            m->regs[region][off/4]=64|(value&~0xfcu)|(value&4)|(m->hold_flag?0:8);
        }
    }
    return failure?-82:0;
}
static uint64_t ticks(void *p)
{ Model *m=p; if(!m->frozen) m->ticks+=3; return m->ticks; }
static uint32_t enter(void *p)
{ Model *m=p; assert(!m->depth); m->depth=1; ++m->enters; return 0x91; }
static void leave(void *p,uint32_t token)
{ Model *m=p; assert(m->depth==1 && token==0x91); m->depth=0; ++m->leaves; }
static void init(Model *m)
{
    memset(m,0,sizeof(*m));
    m->regs[AHV_TWI1_CCU][0x058/4]=0x01000000;
    m->regs[AHV_TWI1_CCU][0x06c/4]=0xa5010001;
    m->regs[AHV_TWI1_CCU][0x2d8/4]=0x50300001;
    m->regs[AHV_TWI1_PIO][0x0fc/4]=0x12340022; /* touch PH0/1 */
    m->regs[AHV_TWI1_CONTROLLER][0x10/4]=0xf8;
    m->regs[AHV_TWI1_CONTROLLER][0x20/4]=0x3a;
    m->regs[AHV_TWI1_CONTROLLER][0x0c/4]=1;
    m->regs[AHV_TWI1_CONTROLLER][0x14/4]=0xa5800000;
    for(unsigned i=0;i<16;++i) m->bytes[i]=(uint8_t)(0x60+i);
}
static AhvTwi1IO io(Model *m)
{ AhvTwi1IO v={m,rd,wr,ticks,enter,leave,120000}; return v; }
static void restored_to(const Model *m,uint32_t pins)
{
    assert(m->regs[0][0x06c/4]==0xa5010001);
    assert(m->regs[0][0x2d8/4]==0x50300001);
    assert(m->regs[1][0x0fc/4]==pins);
    assert(m->regs[2][0x14/4]==0xa5800000);
    assert((m->regs[2][0x0c/4]&0xc4)==0);
    assert((m->regs[2][0x0c/4]&~0xfcu)==1);
    assert(m->enters==m->leaves && !m->depth);
}
static void restored(const Model *m) { restored_to(m,0x12340022); }

static void disabled_pin_ownership(void)
{
    /* Full nibble validation rejects IRQ 6 and reserved high bits too. */
    for(unsigned scl=0;scl<16;++scl) for(unsigned sda=0;sda<16;++sda) {
        Model m;init(&m);AhvTwi1 s={0};AhvTwi1IO v=io(&m);
        uint32_t saved=0x77770022u|(scl<<8)|(sda<<12);
        m.regs[1][0xfc/4]=saved;
        unsigned allowed=(scl==0 || scl==2 || scl==7) &&
                         (sda==0 || sda==2 || sda==7);
        assert(ahv_twi1_start(&s,&v)==(allowed?0:AHV_SENSOR_CONFLICT));
        if(allowed) {
            assert(m.regs[1][0xfc/4]==0x77772222);
            /* Preserve touch and a change to an unrelated mux on release. */
            m.regs[1][0xfc/4]^=0x10000;
            assert(ahv_twi1_stop(&s)==0);
            saved^=0x10000;
        }
        assert(!s.restore_mask && !m.stops);
        restored_to(&m,saved);
    }
    /* Busy/IRQ guards still reject disabled pins without seizing the bus. */
    const uint32_t control[]={8,16,32,128};
    for(unsigned i=0;i<sizeof(control)/sizeof(*control);++i) {
        Model m;init(&m);AhvTwi1 s={0};AhvTwi1IO v=io(&m);
        m.regs[1][0xfc/4]=0x77777722;m.regs[2][0xc/4]=control[i];
        assert(ahv_twi1_start(&s,&v)==AHV_TWI1_BUSY);
        assert(m.regs[1][0xfc/4]==0x77777722 &&
               m.regs[2][0xc/4]==control[i] && !s.restore_mask && !m.stops);
        assert(m.regs[0][0x6c/4]==0xa5010001 &&
               m.regs[0][0x2d8/4]==0x50300001);
        assert(m.enters==m.leaves && !m.depth);
    }
    const uint32_t lines[]={0,0x10,0x20,0x31,0x34};
    for(unsigned i=0;i<sizeof(lines)/sizeof(*lines);++i) {
        Model m;init(&m);AhvTwi1 s={0};AhvTwi1IO v=io(&m);
        m.regs[1][0xfc/4]=0x77777722;m.regs[2][0x20/4]=lines[i];
        assert(ahv_twi1_start(&s,&v)==AHV_TWI1_BUSY);
        assert(!s.restore_mask && !m.stops);restored_to(&m,0x77777722);
    }
    Model m;init(&m);AhvTwi1 s={0};AhvTwi1IO v=io(&m);
    m.regs[1][0xfc/4]=0x77777722;m.regs[2][0x10/4]=0x08;
    assert(ahv_twi1_start(&s,&v)==AHV_TWI1_BUSY);
    assert(!s.restore_mask && !m.stops);restored_to(&m,0x77777722);
}

static void disabled_pin_faults(void)
{
    Model ref;init(&ref);AhvTwi1 r={0};AhvTwi1IO v=io(&ref);
    ref.regs[1][0xfc/4]=0x77777722;
    assert(ahv_twi1_start(&r,&v)==0);
    unsigned reads=ref.reads,writes=ref.writes;
    for(unsigned i=1;i<=reads;++i) {
        Model m;init(&m);AhvTwi1 s={0};v=io(&m);
        m.regs[1][0xfc/4]=0x77777722;m.fail_read=i;
        assert(ahv_twi1_start(&s,&v)==-81);
        assert(ahv_twi1_stop(&s)==0);restored_to(&m,0x77777722);
    }
    for(unsigned applied=0;applied<2;++applied)
        for(unsigned i=1;i<=writes;++i) {
            Model m;init(&m);AhvTwi1 s={0};v=io(&m);
            m.regs[1][0xfc/4]=0x77777722;
            m.fail_write=i;m.apply_failed_write=applied;
            assert(ahv_twi1_start(&s,&v)==-82);
            assert(ahv_twi1_stop(&s)==0);restored_to(&m,0x77777722);
        }
    Model m;init(&m);AhvTwi1 s={0};v=io(&m);
    m.regs[1][0xfc/4]=0x77777722;
    assert(ahv_twi1_start(&s,&v)==0);m.hold_flag=1;m.hold_stop=1;
    uint8_t out=0xbb;
    assert(ahv_twi1_read(&s,0x68,0x75,&out,1)==AHV_TWI1_TIMEOUT);
    assert(out==0xbb && s.stop_pending && s.restore_mask);
    assert(ahv_twi1_stop(&s)==AHV_TWI1_TIMEOUT && s.restore_mask);
    assert(m.regs[1][0xfc/4]==0x77772222 && m.regs[0][0x6c/4]&2);
    m.hold_stop=0;
    assert(ahv_twi1_stop(&s)==0);restored_to(&m,0x77777722);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);
    m.regs[1][0xfc/4]=0x77777722;
    assert(ahv_twi1_start(&s,&v)==0);
    m.regs[1][0xfc/4]=0x77776622; /* IRQ owner appeared behind the lease. */
    assert(ahv_twi1_stop(&s)==AHV_SENSOR_CONFLICT && s.restore_mask);
    assert(m.regs[1][0xfc/4]==0x77776622 && m.regs[0][0x6c/4]&2);
    m.regs[1][0xfc/4]=0x77772222;
    assert(ahv_twi1_stop(&s)==0);restored_to(&m,0x77777722);
}

static void transport_and_ownership(void)
{
    Model m; init(&m); AhvTwi1 s={0}; AhvTwi1IO v=io(&m);
    assert(ahv_twi1_start(&s,&v)==0);
    assert(m.regs[1][0x0fc/4]==0x12342222);
    uint8_t out[6]={0};
    assert(ahv_twi1_read(&s,0x68,0x3b,out,6)==0);
    assert(!memcmp(out,m.bytes,6));
    uint8_t set=0x01;
    assert(ahv_twi1_write(&s,0x68,0x6b,&set,1)==0);
    assert(ahv_twi1_read(&s,0x68,0x3b,out,17)==AHV_SENSOR_INVALID);
    assert(ahv_twi1_start(&s,&v)==AHV_TWI1_BUSY);
    /* Other CCU/PIO users are preserved, including touch PH0/1 and TWI0. */
    m.regs[0][0x06c/4]^=0x10; m.regs[0][0x2d8/4]^=0x10;
    m.regs[1][0x0fc/4]^=0x00010000;
    assert(ahv_twi1_stop(&s)==0 && !s.restore_mask);
    assert(m.regs[0][0x06c/4]==(0xa5010001^0x10));
    assert(m.regs[1][0x0fc/4]==(0x12340022^0x00010000));
    unsigned stops=m.stops;
    assert(ahv_twi1_stop(&s)==0 && m.stops==stops);
}
static void start_faults(void)
{
    Model reference; init(&reference); AhvTwi1 r={0}; AhvTwi1IO v=io(&reference);
    assert(ahv_twi1_start(&r,&v)==0);
    unsigned reads=reference.reads,writes=reference.writes;
    for(unsigned i=1;i<=reads;++i) {
        Model m;init(&m);AhvTwi1 s={0};v=io(&m);m.fail_read=i;
        assert(ahv_twi1_start(&s,&v)==-81);
        assert(ahv_twi1_stop(&s)==0); restored(&m);
    }
    for(unsigned applied=0;applied<2;++applied) {
        for(unsigned i=1;i<=writes;++i) {
            Model m;init(&m);AhvTwi1 s={0};v=io(&m);
            m.fail_write=i;m.apply_failed_write=applied;
            assert(ahv_twi1_start(&s,&v)==-82);
            assert(ahv_twi1_stop(&s)==0);restored(&m);
        }
    }
    Model m;init(&m);AhvTwi1 s={0};v=io(&m);
    m.regs[0][0x58/4]=0;assert(ahv_twi1_start(&s,&v)==AHV_TWI1_CLOCK);
    assert(!m.writes);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);
    m.regs[1][0xfc/4]|=0x100;
    assert(ahv_twi1_start(&s,&v)==AHV_SENSOR_CONFLICT);
    assert(!s.restore_mask);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);m.regs[2][0xc/4]=128;
    assert(ahv_twi1_start(&s,&v)==AHV_TWI1_BUSY);
    assert(m.regs[2][0xc/4]==128 && !s.restore_mask);
}
static void transfer_faults(void)
{
    Model ref;init(&ref);AhvTwi1 r={0};AhvTwi1IO v=io(&ref);
    uint8_t out[6];assert(ahv_twi1_start(&r,&v)==0);
    unsigned first_read=ref.reads,first_write=ref.writes;
    assert(ahv_twi1_read(&r,0x68,0x3b,out,6)==0);
    unsigned nread=ref.reads-first_read,nwrite=ref.writes-first_write;
    for(unsigned i=1;i<=nread;++i) {
        Model m;init(&m);AhvTwi1 s={0};v=io(&m);
        assert(ahv_twi1_start(&s,&v)==0);m.fail_read=m.reads+i;
        memset(out,0xbb,6);assert(ahv_twi1_read(&s,0x68,0x3b,out,6)==-81);
        for(unsigned j=0;j<6;++j) assert(out[j]==0xbb);
        assert(ahv_twi1_stop(&s)==0);restored(&m);
    }
    for(unsigned applied=0;applied<2;++applied) {
        for(unsigned i=1;i<=nwrite;++i) {
            Model m;init(&m);AhvTwi1 s={0};v=io(&m);
            assert(ahv_twi1_start(&s,&v)==0);
            m.fail_write=m.writes+i;m.apply_failed_write=applied;
            memset(out,0xbb,6);assert(ahv_twi1_read(&s,0x68,0x3b,out,6)==-82);
            for(unsigned j=0;j<6;++j) assert(out[j]==0xbb);
            assert(ahv_twi1_stop(&s)==0);restored(&m);
        }
    }
}
static void absent_stuck_and_restore(void)
{
    Model m;init(&m);AhvTwi1 s={0};AhvTwi1IO v=io(&m);
    assert(ahv_twi1_start(&s,&v)==0);m.nack=1;
    AhvSensorBus bus=ahv_twi1_sensor_bus(&s);AhvMpu6050Snapshot snap;
    assert(ahv_mpu6050_probe(&bus,&snap)==AHV_TWI1_STATUS);
    assert(m.stops==1 && !s.faulted);
    assert(ahv_twi1_stop(&s)==0);restored(&m);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);
    assert(ahv_twi1_start(&s,&v)==0);m.hold_flag=1;m.hold_stop=1;
    uint8_t out=0xbb;m.ticks=UINT64_MAX-15;
    assert(ahv_twi1_read(&s,0x68,0x75,&out,1)==AHV_TWI1_TIMEOUT);
    assert(out==0xbb && s.stop_pending && s.faulted && s.restore_mask);
    assert(ahv_twi1_stop(&s)==AHV_TWI1_TIMEOUT && s.restore_mask);
    assert(m.regs[0][0x6c/4]&2); /* prerequisites retained */
    m.hold_stop=0;
    assert(ahv_twi1_stop(&s)==0 && !s.restore_mask);restored(&m);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);
    assert(ahv_twi1_start(&s,&v)==0);m.frozen=1;
    assert(ahv_twi1_read(&s,0x68,0x75,&out,1)==AHV_TWI1_TIMEOUT);
    assert(ahv_twi1_stop(&s)==0);restored(&m);
    init(&m);memset(&s,0,sizeof(s));v=io(&m);
    assert(ahv_twi1_start(&s,&v)==0);m.regs[2][0x10/4]=0x08;
    assert(ahv_twi1_read(&s,0x68,0x75,&out,1)==AHV_TWI1_BUSY);
    assert(ahv_twi1_stop(&s)==AHV_TWI1_BUSY && m.stops==0);
    m.regs[2][0x10/4]=0xf8;m.regs[1][0xfc/4]^=0x100;
    assert(ahv_twi1_stop(&s)==AHV_SENSOR_CONFLICT && s.restore_mask);
    assert(m.regs[0][0x6c/4]&2);
    m.regs[1][0xfc/4]^=0x100;
    assert(ahv_twi1_stop(&s)==0);restored(&m);
}
int main(void)
{
    disabled_pin_ownership();disabled_pin_faults();
    transport_and_ownership();start_faults();transfer_faults();absent_stuck_and_restore();
    puts("SYNTHETIC_TWI1_FAULTS_PASS");return 0;
}
