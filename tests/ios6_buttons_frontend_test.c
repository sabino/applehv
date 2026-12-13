/* SPDX-License-Identifier: MIT
 * Original SYNTHETIC modeled input + timer/lifecycle fixture; no Apple code.
 */
#include "frontend.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
typedef struct {
    Ios6ButtonsState state;
    uint32_t mask,counter,poll_us,read_us;
    unsigned samples,cancels,emits,input[32],value[32];
    int fail_snapshot,fail_poll,fail_read,quiesce_on_emit;
} Fixture;
static int snapshot(void *o,uint32_t *m,uint32_t *c)
{ Fixture *f=o;++f->samples;if(f->fail_snapshot)return 0;*m=f->mask;*c=f->counter;return 1; }
static int poll_after(void *o,uint32_t us)
{ Fixture *f=o;f->poll_us=us;return !f->fail_poll; }
static int read_after(void *o,uint32_t us)
{ Fixture *f=o;f->read_us=us;return !f->fail_read; }
static void cancel(void *o)
{ Fixture *f=o;++f->cancels;f->poll_us=f->read_us=0; }
static void emit(void *,unsigned,unsigned);
static const Ios6ButtonsOps ops={snapshot,poll_after,read_after,cancel,emit};
static void emit(void *o,unsigned n,unsigned v)
{
    Fixture *f=o;assert(n<2 && v<=1 && f->emits<32);
    f->input[f->emits]=n;f->value[f->emits++]=v;
    if(f->quiesce_on_emit)ios6_buttons_quiesce(&f->state,&ops,f);
}
static void init(Fixture *f,uint32_t mask,uint32_t counter)
{
    memset(f,0,sizeof(*f));f->mask=mask;f->counter=counter;
    assert(ios6_buttons_admit(&f->state,&ops,f));
    assert(ios6_buttons_enable(&f->state,&ops,f,1));
    assert(f->read_us==14000 && f->poll_us==5000 && f->state.pending);
}
int main(void)
{
    Fixture f={0};uint32_t out=77;
    assert(!ios6_buttons_input(2,0,&out) && out==77);
    assert(!ios6_buttons_input(0,4,&out) && out==77);
    assert(!ios6_buttons_input(0,0,0));
    for(unsigned mask=0;mask<4;++mask)for(unsigned n=0;n<2;++n)
        assert(ios6_buttons_input(n,mask,&out) && out==((mask>>n)&1));
    f.mask=4;assert(!ios6_buttons_admit(&f.state,&ops,&f) && !f.state.owner);
    f.mask=0;f.fail_snapshot=1;assert(!ios6_buttons_admit(&f.state,&ops,&f));
    init(&f,0,100);
    assert(!ios6_buttons_admit(&f.state,&ops,&f));
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==2 && !f.value[0] && !f.value[1]);
    assert(ios6_buttons_poll(&f.state,&ops,&f) && !f.state.pending);
    /* P down, then H down before settling: no cached/released fake sample. */
    f.mask=1;++f.counter;assert(ios6_buttons_poll(&f.state,&ops,&f) && f.state.pending);
    assert(f.read_us==14000 && f.emits==2);
    f.mask=3;++f.counter;assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==2);
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==4 && f.value[2] && f.value[3]);
    f.mask=2;++f.counter;assert(ios6_buttons_poll(&f.state,&ops,&f));
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==6 && !f.value[4] && f.value[5]);
    f.mask=0;++f.counter;assert(ios6_buttons_poll(&f.state,&ops,&f));
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==8 && !f.value[6] && !f.value[7]);
    /* Disable cancels both timers and prevents stale callbacks/rearm. */
    assert(ios6_buttons_enable(&f.state,&ops,&f,0));
    unsigned samples=f.samples;f.mask=3;++f.counter;
    assert(ios6_buttons_poll(&f.state,&ops,&f) && ios6_buttons_read(&f.state,&ops,&f));
    assert(f.samples==samples && f.emits==8 && !f.poll_us && !f.read_us);
    assert(ios6_buttons_enable(&f.state,&ops,&f,1));
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==10 && f.value[8] && f.value[9]);
    f.mask=4;++f.counter;
    assert(!ios6_buttons_poll(&f.state,&ops,&f) && f.emits==10);
    f.state.pending=1;assert(!ios6_buttons_read(&f.state,&ops,&f) && f.emits==10);
    ios6_buttons_quiesce(&f.state,&ops,&f);
    assert(!f.state.owner && !f.state.active && !f.state.enabled && !f.poll_us && !f.read_us);
    samples=f.samples;assert(ios6_buttons_poll(&f.state,&ops,&f) && ios6_buttons_read(&f.state,&ops,&f));
    assert(samples==f.samples);
    assert(!ios6_buttons_enable(&f.state,&ops,&f,1));
    /* Counter rollover is a genuine change; failed scheduling never success. */
    init(&f,0,UINT32_MAX);assert(ios6_buttons_read(&f.state,&ops,&f));
    f.counter=0;f.mask=1;assert(ios6_buttons_poll(&f.state,&ops,&f) && f.state.notifications==1);
    f.fail_read=1;assert(!ios6_buttons_enable(&f.state,&ops,&f,1) && !f.state.enabled);
    f.fail_read=0;f.fail_poll=1;assert(!ios6_buttons_enable(&f.state,&ops,&f,1) && !f.state.enabled);
    f.fail_poll=0;assert(ios6_buttons_enable(&f.state,&ops,&f,1));
    f.quiesce_on_emit=1;samples=f.emits;
    assert(ios6_buttons_read(&f.state,&ops,&f) && f.emits==samples+1 && !f.state.owner);
    puts("SYNTHETIC_IOS6_TWO_VIRTUAL_BUTTONS_PASS");
}
