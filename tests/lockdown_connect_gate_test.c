/* SPDX-License-Identifier: MIT */
/* Actual policy, original synthetic observed-owner inputs. No silicon/guest
 * claim: the fixture explicitly acknowledges modelled owner transitions. */
#include "lockdown_connect_gate.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static AhvLockdownConnectGate gate;
static AhvLockdownConnectInput input;
static AhvLockdownConnectDecision decision;
static unsigned on_calls,off_calls;
static void init(uint64_t tick)
{
    gate=(AhvLockdownConnectGate){0};
    input=(AhvLockdownConnectInput){.generation=7,.frequency=24000000,
        .now=tick,.admission_on=1};
    on_calls=off_calls=0;
    assert(!ahv_lockdown_connect_gate_init(&gate,7,tick,24000000));
}
static void step(void)
{assert(!ahv_lockdown_connect_gate_step(&gate,&input,&decision));}
static void complete(uint64_t at)
{
    assert(decision.action);uint32_t on=decision.action==AHV_LOCKDOWN_CONNECT_ON;
    if(on)++on_calls;else ++off_calls;
    input.now=at;input.soft_attached=input.controller_connected=on;
    assert(!ahv_lockdown_connect_gate_complete(&gate,7,decision.ticket,at,on,on,0,0));
}
static void waiting(void)
{
    init(9);step();assert(decision.held && !decision.action && !decision.timed_out);
    input.now=9+AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS-1;step();assert(!decision.action);
    input.listener_ready=1;step();assert(decision.action==AHV_LOCKDOWN_CONNECT_ON);
    assert(decision.listener_observed && !decision.timed_out);
    complete(input.now);step();assert(!decision.action && decision.desired_softconnect);
    /* A later census drop is not an invented physical disconnect or restart. */
    input.listener_ready=0;input.now++;step();assert(!decision.action);
    assert(on_calls==1 && !off_calls);
}
static void deadline(void)
{
    init(0);input.now=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS-1;step();assert(!decision.action);
    input.now++;step();assert(decision.action==AHV_LOCKDOWN_CONNECT_ON && decision.timed_out);
    complete(input.now);step();assert(!decision.action && decision.timed_out);
    assert(!decision.listener_observed && on_calls==1 && !off_calls);
    /* Near UINT64_MAX uses subtraction, never wraps a constructed deadline. */
    init(UINT64_MAX-AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS);
    input.now=UINT64_MAX;step();assert(decision.timed_out && decision.action==1);
}
static void recycle(void)
{
    init(0);input.now=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS;step();complete(input.now);
    input.now++;input.listener_ready=1;step();assert(decision.action==2 && decision.recycle);
    uint32_t ticket=decision.ticket;step();assert(!decision.action && decision.pending &&
        decision.ticket==ticket && !decision.desired_softconnect);
    decision.action=AHV_LOCKDOWN_CONNECT_OFF;complete(input.now+10);
    uint64_t detached=input.now;
    input.now=detached+AHV_LOCKDOWN_CONNECT_SETTLE_TICKS-1;step();
    assert(!decision.action && decision.settling && decision.held);
    input.now++;step();assert(decision.action==1 && !decision.settling);complete(input.now);
    for(unsigned i=0;i<10;++i) {input.listener_ready=i&1;input.now++;step();assert(!decision.action);}
    assert(on_calls==2 && off_calls==1 && gate.recycle_completed);
    /* Real controller admission remains authoritative after the one recycle. */
    input.admission_on=0;step();assert(decision.action==2);complete(input.now);
    assert(gate.phase!=AHV_LOCKDOWN_CONNECT_SETTLE);step();assert(!decision.action);
    input.admission_on=1;step();assert(decision.action==1);complete(input.now);
    assert(on_calls==3 && off_calls==2);
}
static void inherited(void)
{
    init(100);input.soft_attached=input.controller_connected=1;step();
    assert(decision.action==2 && decision.held && !decision.recycle);complete(101);
    input.listener_ready=1;step();assert(decision.action==1 && !decision.recycle);complete(102);
    assert(off_calls==1 && on_calls==1);
    init(100);input.soft_attached=input.controller_connected=input.listener_ready=1;step();
    assert(decision.action==2 && decision.recycle);complete(101);
    input.now=101+AHV_LOCKDOWN_CONNECT_SETTLE_TICKS;step();assert(decision.action==1);
    complete(input.now);assert(off_calls==1 && on_calls==1 && gate.recycle_completed);
}
static void pending(void)
{
    init(0);input.now=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS;step();uint32_t ticket=decision.ticket;
    input.listener_ready=1;step();assert(!decision.action && decision.pending);
    assert(gate.recycle_required);decision.action=1;decision.ticket=ticket;complete(input.now);
    step();assert(decision.action==2);complete(input.now);
    input.now+=AHV_LOCKDOWN_CONNECT_SETTLE_TICKS;step();assert(decision.action==1);complete(input.now);
    assert(off_calls==1 && on_calls==2 && gate.recycle_completed);
    /* The first listener may arrive while a prior HOLD disconnect is in flight.
     * That real OFF satisfies the recycle; no second OFF is requested. */
    init(0);input.soft_attached=input.controller_connected=1;step();ticket=decision.ticket;
    input.listener_ready=1;step();assert(!decision.action && decision.pending);
    decision.action=2;decision.ticket=ticket;complete(input.now);
    input.now+=AHV_LOCKDOWN_CONNECT_SETTLE_TICKS;step();assert(decision.action==1);complete(input.now);
    assert(off_calls==1 && on_calls==1 && gate.recycle_completed);
}
static void admission(void)
{
    init(0);input.listener_ready=1;input.admission_on=0;step();
    assert(decision.held && !decision.action);input.admission_on=1;step();assert(decision.action==1);
    complete(0);input.admission_on=0;step();assert(decision.action==2);complete(0);
    /* No made-up ON merely because a timeout or listener exists. */
    input.now=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS*2;step();assert(!decision.action && decision.held);
}
static void observation(void)
{
    init(0);input.connection_uncertain=1;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5);
    assert(decision.fault==AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION && !decision.action);
    input.connection_uncertain=0;input.listener_ready=1;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5 && !decision.action);
    init(0);input.soft_attached=1;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5 && !decision.action);
    init(0);input.listener_ready=1;step();uint32_t ticket=decision.ticket;
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket,0,1,0,0,0)==-5);
    assert(gate.fault==AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION);
    init(0);input.listener_ready=1;step();ticket=decision.ticket;
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket,0,1,1,1,0)==-5);
}
static void operation(void)
{
    init(0);input.listener_ready=1;step();uint32_t ticket=decision.ticket;
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket,0,0,0,0,-17)==-17);
    assert(gate.error==-17 && gate.fault==AHV_LOCKDOWN_CONNECT_FAULT_OPERATION);
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-17 && !decision.action);
    assert(ahv_lockdown_connect_gate_cancel(&gate,7)==-2);
}
static void clock_cases(void)
{
    init(100);input.now=99;assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5);
    assert(decision.fault==AHV_LOCKDOWN_CONNECT_FAULT_CLOCK);
    init(100);input.frequency=24000001;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5);
    init(100);input.listener_ready=1;step();
    assert(ahv_lockdown_connect_gate_complete(&gate,7,decision.ticket,99,1,1,0,0)==-5);
    init(UINT64_MAX);input.now=0;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5 && !decision.action);
}
static void lifetime(void)
{
    init(0);AhvLockdownConnectGate before=gate;
    assert(ahv_lockdown_connect_gate_init(&gate,8,0,24000000)==-2);
    assert(!memcmp(&before,&gate,sizeof(gate)));
    input.generation=8;assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-1);
    assert(!memcmp(&before,&gate,sizeof(gate)));input.generation=7;
    input.listener_ready=1;step();uint32_t ticket=decision.ticket;before=gate;
    assert(ahv_lockdown_connect_gate_cancel(&gate,7)==-2);
    assert(ahv_lockdown_connect_gate_complete(&gate,8,ticket,0,1,1,0,0)==-1);
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket+1,0,1,1,0,0)==-1);
    assert(!memcmp(&before,&gate,sizeof(gate)));complete(0);before=gate;
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket,0,1,1,0,0)==-1);
    assert(!memcmp(&before,&gate,sizeof(gate)));
    assert(!ahv_lockdown_connect_gate_cancel(&gate,7));
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-3 && !decision.action);
    assert(decision.cancelled);assert(!ahv_lockdown_connect_gate_cancel(&gate,7));
    assert(ahv_lockdown_connect_gate_init(&gate,7,1,24000000)==-1);
    assert(!ahv_lockdown_connect_gate_init(&gate,8,1,24000000));
    assert(ahv_lockdown_connect_gate_complete(&gate,7,ticket,1,1,1,0,0)==-1);
}
static void reset_stability(void)
{
    init(10);input.now=10+AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS;step();complete(input.now);
    /* Bus reset does not recreate the transport or reset this deadline. */
    for(unsigned i=0;i<10;++i) {input.now++;step();assert(decision.timed_out && !decision.action);}
    input.listener_ready=1;step();complete(input.now);input.now+=AHV_LOCKDOWN_CONNECT_SETTLE_TICKS;
    step();complete(input.now);for(unsigned i=0;i<10;++i) {input.now++;step();assert(!decision.action);}
    assert(gate.sequence==3 && gate.generation==7);
}
static void guards(void)
{
    AhvLockdownConnectGate zero={0};
    assert(ahv_lockdown_connect_gate_init(0,1,0,24000000)==-1);
    assert(ahv_lockdown_connect_gate_init(&zero,0,0,24000000)==-1);
    assert(ahv_lockdown_connect_gate_init(&zero,1,0,0)==-1);
    assert(ahv_lockdown_connect_gate_step(&zero,&input,&decision)==-3);
    init(0);AhvLockdownConnectGate before=gate;input.listener_ready=2;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-1);
    assert(!memcmp(&before,&gate,sizeof(gate)));
    input.listener_ready=1;gate.sequence=UINT32_MAX;
    assert(ahv_lockdown_connect_gate_step(&gate,&input,&decision)==-5 && !decision.action);
    assert(decision.fault==AHV_LOCKDOWN_CONNECT_FAULT_TICKET);
}
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
static void timed(void)
{
    init(10);input.listener_ready=1;step();complete(10);
    uint64_t delay=(uint64_t)AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS*24000000;
    input.now=10+delay-1;step();assert(!decision.action && !gate.timed_reconnects);
    input.now++;step();assert(decision.action==2 && decision.recycle && gate.timed_reconnects==1);
    uint32_t ticket=decision.ticket;step();assert(!decision.action && decision.ticket==ticket);
    decision.action=2;complete(input.now);uint64_t off=input.now;
    input.now=off+6000000-1;step();assert(!decision.action && decision.held);
    input.now++;step();assert(decision.action==1);complete(input.now);
    assert(gate.recycle_completed && on_calls==2 && off_calls==1);
    input.now+=delay;
#if AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT == 2
    step();assert(decision.action==2 && gate.timed_reconnects==2);complete(input.now);
    input.now+=6000000;step();assert(decision.action==1);complete(input.now);
    input.now+=delay;
#endif
    for(unsigned i=0;i<10;++i){input.now+=delay;step();assert(!decision.action);}
    assert(gate.timed_reconnects==AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT);
    assert(on_calls==1+AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT && off_calls==AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT);
}
#endif
int main(int argc,char **argv)
{
    assert(argc==2);
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
    if(!strcmp(argv[1],"timed")){timed();puts("SYNTHETIC_LOCKDOWN_CONNECT_GATE_PASS");return 0;}
#endif
    if(!strcmp(argv[1],"waiting"))waiting();
    else if(!strcmp(argv[1],"deadline"))deadline();
    else if(!strcmp(argv[1],"recycle"))recycle();
    else if(!strcmp(argv[1],"inherited"))inherited();
    else if(!strcmp(argv[1],"pending"))pending();
    else if(!strcmp(argv[1],"admission"))admission();
    else if(!strcmp(argv[1],"observation"))observation();
    else if(!strcmp(argv[1],"operation"))operation();
    else if(!strcmp(argv[1],"clock"))clock_cases();
    else if(!strcmp(argv[1],"lifetime"))lifetime();
    else if(!strcmp(argv[1],"reset"))reset_stability();
    else if(!strcmp(argv[1],"guards"))guards();
    else assert(0);
    puts("SYNTHETIC_LOCKDOWN_CONNECT_GATE_PASS");return 0;
}
