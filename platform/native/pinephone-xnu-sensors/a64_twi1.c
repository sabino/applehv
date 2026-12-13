/* SPDX-License-Identifier: MIT */
/* Original A64 one-byte register transport. Register facts are cited in the
 * sensor draft; no Linux driver implementation is copied. */
#include "a64_twi1.h"

enum { DATA=0x08, CONTROL=0x0c, STATUS=0x10, CLOCK=0x14, RESET=0x18,
       LINE=0x20, ACK=4, FLAG=8, STOP=16, START=32, BUS=64, INT_EN=128,
       IDLE=0xf8, MAX_BYTES=16, POLL_LIMIT=100000 };
static const uint32_t offsets[5] = {0x06c,0x2d8,0x0fc,CLOCK,CONTROL};
static const uint32_t masks[5] = {2,2,0xff00,0x7f,BUS|ACK|INT_EN};
static const unsigned regions[5] = {
    AHV_TWI1_CCU,AHV_TWI1_CCU,AHV_TWI1_PIO,
    AHV_TWI1_CONTROLLER,AHV_TWI1_CONTROLLER
};

static int get(AhvTwi1 *s, unsigned region, uint32_t offset, uint32_t *out)
{ return s->io.read(s->io.context,region,offset,out); }
static int put(AhvTwi1 *s, unsigned region, uint32_t offset, uint32_t value)
{ return s->io.write(s->io.context,region,offset,value); }
static int ctl(AhvTwi1 *s, uint32_t value)
{
    uint32_t current;
    int rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&current);
    if(rc) return rc;
    value=(current&~(uint32_t)(ACK|FLAG|STOP|START|BUS|INT_EN))|value;
    s->restore_mask |= 1u<<4;
    s->expected[4] = value;
    return put(s,AHV_TWI1_CONTROLLER,CONTROL,value);
}
static int expired(AhvTwi1 *s, uint64_t started)
{ return s->io.counter(s->io.context)-started >= s->io.timeout_ticks; }

static int prerequisites(AhvTwi1 *s)
{
    uint32_t value;
    int rc=get(s,AHV_TWI1_CCU,0x058,&value);
    if(rc) return rc;
    if((value&0x0303001fu)!=0x01000000u) return AHV_TWI1_CLOCK;
    for(unsigned i=0;i<3;++i) {
        rc=get(s,regions[i],offsets[i],&value);
        if(rc) return rc;
        if((value&masks[i])!=(s->expected[i]&masks[i]))
            return AHV_SENSOR_CONFLICT;
    }
    return 0;
}

static int field(AhvTwi1 *s, unsigned i, uint32_t value)
{
    uint32_t current, after;
    int rc=get(s,regions[i],offsets[i],&current);
    if(rc) return rc;
    /* Nobody may change a leased field behind this serialized owner. */
    if((s->restore_mask&(1u<<i)) &&
       (current&masks[i])!=(s->expected[i]&masks[i]) &&
       (current&masks[i])!=(s->saved[i]&masks[i]))
        return AHV_SENSOR_CONFLICT;
    s->expected[i]=(current&~masks[i])|(value&masks[i]);
    s->restore_mask|=1u<<i; /* before a possibly ambiguous write */
    rc=put(s,regions[i],offsets[i],s->expected[i]);
    if(rc) return rc;
    rc=get(s,regions[i],offsets[i],&after);
    if(rc) return rc;
    return (after&masks[i])==(value&masks[i]) ? 0 : AHV_SENSOR_VERIFY;
}

static int restore(AhvTwi1 *s)
{
    for(unsigned n=5;n;--n) {
        unsigned i=n-1;
        if(!(s->restore_mask&(1u<<i))) continue;
        uint32_t current,after;
        int rc=get(s,regions[i],offsets[i],&current);
        if(rc) return rc; /* keep prerequisites until the dependent restore */
        if((current&masks[i])!=(s->saved[i]&masks[i])) {
            if((current&masks[i])!=(s->expected[i]&masks[i]))
                return AHV_SENSOR_CONFLICT;
            rc=put(s,regions[i],offsets[i],
                   (current&~masks[i])|(s->saved[i]&masks[i]));
            if(rc) return rc;
            rc=get(s,regions[i],offsets[i],&after);
            if(rc) return rc;
            if((after&masks[i])!=(s->saved[i]&masks[i]))
                return AHV_SENSOR_VERIFY;
        }
        s->restore_mask&=~(1u<<i);
    }
    return 0;
}

static int wait_state(AhvTwi1 *s, uint64_t began, uint8_t wanted,
                       unsigned stage)
{
    s->stage=stage;
    for(unsigned i=0;i<POLL_LIMIT;++i) {
        uint32_t c,v;
        int rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&c);
        if(rc) return rc;
        s->control=c;
        if(c&FLAG) {
            /* The status may lag IFLG in polled mode. At the required 24 MHz
             * counter, 3 ticks exceed the documented 100 ns settling time. */
            uint64_t settle=s->io.counter(s->io.context);
            unsigned j;
            for(j=0;j<1000;++j) {
                if(s->io.counter(s->io.context)-settle>=3u) break;
            }
            if(j==1000 || expired(s,began)) return AHV_TWI1_TIMEOUT;
            rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&v);
            if(rc) return rc;
            s->status=v&0xffu;
            return s->status==wanted ? 0 : AHV_TWI1_STATUS;
        }
        if(expired(s,began)) break;
    }
    return AHV_TWI1_TIMEOUT;
}

static int stop_bus(AhvTwi1 *s)
{
    /* STOP gets a fresh bounded cleanup budget even after transfer expiry. */
    uint64_t began=s->io.counter(s->io.context);
    int rc=ctl(s,BUS|STOP|FLAG);
    if(rc) return rc;
    for(unsigned i=0;i<POLL_LIMIT;++i) {
        uint32_t c,v;
        rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&c);
        if(rc) return rc;
        rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&v);
        if(rc) return rc;
        if(!(c&(STOP|START)) && (v&0xffu)==IDLE) {
            uint32_t line;
            rc=get(s,AHV_TWI1_CONTROLLER,LINE,&line);
            if(rc) return rc;
            if((line&0x30u)!=0x30u) {
                if(expired(s,began)) break;
                continue;
            }
            s->stop_pending=0;
            return 0;
        }
        if(expired(s,began)) break;
    }
    return AHV_TWI1_TIMEOUT;
}

int ahv_twi1_start(AhvTwi1 *s, const AhvTwi1IO *io)
{
    if(!s || !io || !io->read || !io->write || !io->counter ||
       !io->enter || !io->leave || !io->timeout_ticks ||
       io->timeout_ticks>240000u) return AHV_SENSOR_INVALID;
    if(s->active || s->busy || s->restore_mask) return AHV_TWI1_BUSY;
    s->io=*io;
    uint32_t token=io->enter(io->context), apb, value;
    int rc=get(s,AHV_TWI1_CCU,0x058,&apb);
    if(rc) goto done;
    /* Never retune the APB2 clock shared with touch/UART. */
    if((apb&0x0303001fu)!=0x01000000u) { rc=AHV_TWI1_CLOCK; goto done; }
    for(unsigned i=0;i<3;++i) {
        rc=get(s,regions[i],offsets[i],&s->saved[i]);
        if(rc) goto done;
        s->expected[i]=s->saved[i];
    }
    rc=field(s,0,2); if(rc) goto failed;
    rc=field(s,1,2); if(rc) goto failed;
    /* A64 User Manual v1.1, section 3.21.2.55, p401: PH2/3 mux 7 is
     * IO Disable; IRQ is 6. Acquire only input, TWI1 or disabled pins,
     * rejecting GPIO outputs, IRQs and reserved bits in the full nibble. */
    value=s->saved[2]&0xff00u;
    if((value&0x0f00u)!=0 && (value&0x0f00u)!=0x0200u &&
       (value&0x0f00u)!=0x0700u) {
        rc=AHV_SENSOR_CONFLICT; goto failed;
    }
    if((value&0xf000u)!=0 && (value&0xf000u)!=0x2000u &&
       (value&0xf000u)!=0x7000u) {
        rc=AHV_SENSOR_CONFLICT; goto failed;
    }
    for(unsigned i=3;i<5;++i) {
        rc=get(s,regions[i],offsets[i],&s->saved[i]);
        if(rc) goto failed;
        s->expected[i]=s->saved[i];
    }
    if(s->saved[4]&(INT_EN|START|STOP|FLAG)) {
        rc=AHV_TWI1_BUSY; goto failed;
    }
    rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&value); if(rc) goto failed;
    if((value&0xffu)!=IDLE) { rc=AHV_TWI1_BUSY; goto failed; }
    rc=field(s,2,0x2200); if(rc) goto failed;
    rc=get(s,AHV_TWI1_CONTROLLER,LINE,&value); if(rc) goto failed;
    if((value&0x35u)!=0x30u) { rc=AHV_TWI1_BUSY; goto failed; }
    /* APB2 / (10*(M+1)*2^N) = 400 kHz; M=5, N=0. */
    rc=field(s,3,5u<<3); if(rc) goto failed;
    rc=field(s,4,BUS); if(rc) goto failed;
    s->active=1; s->faulted=0; s->cleanup_error=0;
    goto done;
failed:
    s->cleanup_error=restore(s);
done:
    io->leave(io->context,token);
    return rc;
}

int ahv_twi1_stop(AhvTwi1 *s)
{
    if(!s || !s->io.enter || !s->io.leave) return AHV_SENSOR_INVALID;
    uint32_t token=s->io.enter(s->io.context);
    if(s->busy) { s->io.leave(s->io.context,token); return AHV_TWI1_BUSY; }
    s->active=0;
    int rc=0;
    if(s->restore_mask&((1u<<3)|(1u<<4))) rc=prerequisites(s);
    if(!rc && s->stop_pending) rc=stop_bus(s);
    else if(!rc && (s->restore_mask&((1u<<3)|(1u<<4)))) {
        uint32_t value;
        rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&value);
        if(!rc && (value&0xffu)!=IDLE) rc=AHV_TWI1_BUSY;
    }
    if(!rc) rc=restore(s);
    s->cleanup_error=rc;
    if(!rc) s->faulted=0;
    s->io.leave(s->io.context,token);
    return rc;
}

int ahv_twi1_quiesce(AhvTwi1 *s)
{
    if(!s || !s->io.enter || !s->io.leave) return AHV_SENSOR_INVALID;
    uint32_t token=s->io.enter(s->io.context);
    if(s->busy || !s->active) {
        s->io.leave(s->io.context,token);return AHV_TWI1_BUSY;
    }
    int rc=prerequisites(s);
    uint32_t value;
    if(!rc) rc=get(s,AHV_TWI1_CONTROLLER,CLOCK,&value);
    if(!rc && (value&masks[3])!=(s->expected[3]&masks[3])) rc=AHV_SENSOR_CONFLICT;
    if(!rc) rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&value);
    if(!rc && ((value&INT_EN) || !(value&BUS))) rc=AHV_SENSOR_CONFLICT;
    if(!rc && s->stop_pending) rc=stop_bus(s);
    else if(!rc) {
        rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&value);
        if(!rc && (value&(INT_EN|START|STOP))) rc=AHV_TWI1_BUSY;
        if(!rc) rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&value);
        if(!rc && (value&0xffu)!=IDLE) rc=AHV_TWI1_BUSY;
        if(!rc) rc=get(s,AHV_TWI1_CONTROLLER,LINE,&value);
        if(!rc && (value&0x35u)!=0x30u) rc=AHV_TWI1_BUSY;
    }
    s->cleanup_error=rc;
    if(!rc) s->faulted=0;
    s->io.leave(s->io.context,token);return rc;
}

static int transfer(AhvTwi1 *s, uint8_t address, uint8_t reg,
                     uint8_t *out, const uint8_t *in, uint32_t count)
{
    if(!s || address>0x7fu || !count || count>MAX_BYTES ||
       (!out && !in)) return AHV_SENSOR_INVALID;
    if(!s->io.enter || !s->io.leave) return AHV_SENSOR_NOT_READY;
    uint32_t token=s->io.enter(s->io.context);
    if(!s->active || s->faulted || s->busy) {
        s->io.leave(s->io.context,token); return AHV_TWI1_BUSY;
    }
    s->busy=1;
    uint8_t scratch[MAX_BYTES];
    uint64_t began=s->io.counter(s->io.context);
    uint32_t value;
    int rc=prerequisites(s);
    if(rc) goto done;
    rc=get(s,AHV_TWI1_CONTROLLER,CLOCK,&value);
    if(rc) goto done;
    if((value&masks[3])!=(s->expected[3]&masks[3])) {
        rc=AHV_SENSOR_CONFLICT;goto done;
    }
    rc=get(s,AHV_TWI1_CONTROLLER,CONTROL,&value);
    if(rc) goto done;
    if(value&(START|STOP|INT_EN)) {rc=AHV_TWI1_BUSY;goto done;}
    rc=get(s,AHV_TWI1_CONTROLLER,STATUS,&value);
    if(rc || (value&0xffu)!=IDLE) {
        if(!rc) rc=AHV_TWI1_BUSY;
        goto done; /* do not STOP someone else's transfer */
    }
    s->stop_pending=1; /* before a possibly applied START write */
    rc=ctl(s,BUS|START); if(rc) goto cleanup;
    rc=wait_state(s,began,0x08,1); if(rc) goto cleanup;
    rc=put(s,AHV_TWI1_CONTROLLER,DATA,(uint32_t)address<<1); if(rc) goto cleanup;
    rc=ctl(s,BUS|FLAG); if(rc) goto cleanup;
    rc=wait_state(s,began,0x18,2); if(rc) goto cleanup;
    rc=put(s,AHV_TWI1_CONTROLLER,DATA,reg); if(rc) goto cleanup;
    rc=ctl(s,BUS|FLAG); if(rc) goto cleanup;
    rc=wait_state(s,began,0x28,3); if(rc) goto cleanup;
    if(out) {
        rc=ctl(s,BUS|START|FLAG); if(rc) goto cleanup;
        rc=wait_state(s,began,0x10,4); if(rc) goto cleanup;
        rc=put(s,AHV_TWI1_CONTROLLER,DATA,((uint32_t)address<<1)|1u);
        if(rc) goto cleanup;
        rc=ctl(s,BUS|FLAG); if(rc) goto cleanup;
        rc=wait_state(s,began,0x40,5); if(rc) goto cleanup;
    }
    for(uint32_t i=0;i<count;++i) {
        if(in) { rc=put(s,AHV_TWI1_CONTROLLER,DATA,in[i]); if(rc) goto cleanup; }
        rc=ctl(s,BUS|FLAG|((out && i+1u<count)?ACK:0)); if(rc) goto cleanup;
        rc=wait_state(s,began,in?0x28:(i+1u<count?0x50:0x58),6+i);
        if(rc) goto cleanup;
        if(out) {
            rc=get(s,AHV_TWI1_CONTROLLER,DATA,&value); if(rc) goto cleanup;
            scratch[i]=(uint8_t)value;
        }
    }
cleanup:
    s->cleanup_error=stop_bus(s);
    if(s->cleanup_error) s->faulted=1;
    if(!rc) rc=s->cleanup_error;
    if(!rc && out) for(uint32_t i=0;i<count;++i) out[i]=scratch[i];
done:
    s->last_error=(uint32_t)rc;
    s->busy=0;
    s->io.leave(s->io.context,token);
    return rc;
}

int ahv_twi1_read(void *context, uint8_t address, uint8_t reg,
                   uint8_t *out, uint32_t count)
{
    if(!out) return AHV_SENSOR_INVALID;
    return transfer(context,address,reg,out,0,count);
}
int ahv_twi1_write(void *context, uint8_t address, uint8_t reg,
                    const uint8_t *in, uint32_t count)
{
    if(!in) return AHV_SENSOR_INVALID;
    return transfer(context,address,reg,0,in,count);
}
uint64_t ahv_twi1_counter(void *context)
{
    AhvTwi1 *s=context;
    return s->io.counter(s->io.context);
}
AhvSensorBus ahv_twi1_sensor_bus(AhvTwi1 *s)
{
    AhvSensorBus bus={s,ahv_twi1_read,ahv_twi1_write,ahv_twi1_counter};
    return bus;
}
