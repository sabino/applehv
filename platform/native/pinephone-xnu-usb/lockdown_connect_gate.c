/* SPDX-License-Identifier: MIT */
#include "lockdown_connect_gate.h"
#if defined(AHV_USB_LOCKDOWN_CONNECT_GATE) && AHV_USB_LOCKDOWN_CONNECT_GATE
#if AHV_USB_LOCKDOWN_CONNECT_GATE != 1
#error AHV_USB_LOCKDOWN_CONNECT_GATE_must_be_one
#endif
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
#ifndef AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT
#define AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT 1
#endif
#if AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS < 60 || AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS > 90 || AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT < 1 || AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT > 2
#error timed_reconnect_policy_out_of_bounds
#endif
#endif
#define INITIALIZED UINT32_C(0x4c444731)
static void clear(void *object,unsigned bytes)
{
    volatile uint8_t *p=object;
    for(unsigned i=0;i<bytes;++i)p[i]=0;
}
static int fail(AhvLockdownConnectGate *g,uint32_t fault,int rc)
{
    g->phase=AHV_LOCKDOWN_CONNECT_FAULT;g->fault=fault;g->error=rc;
    return rc;
}
static int clock_check(AhvLockdownConnectGate *g,uint64_t now,uint32_t frequency)
{
    if(frequency!=AHV_LOCKDOWN_CONNECT_FREQUENCY || now<g->last_tick)
        return fail(g,AHV_LOCKDOWN_CONNECT_FAULT_CLOCK,AHV_LOCKDOWN_CONNECT_IO);
    g->last_tick=now;return 0;
}
static void describe(const AhvLockdownConnectGate *g,AhvLockdownConnectDecision *d)
{
    d->timed_out=g->timed_out;d->listener_observed=g->listener_observed;
    d->recycle=g->recycle_started;d->settling=g->phase==AHV_LOCKDOWN_CONNECT_SETTLE;
    d->pending=g->pending_ticket!=0;d->ticket=g->pending_ticket;
    d->cancelled=g->phase==AHV_LOCKDOWN_CONNECT_CANCELLED;
    d->fault=g->fault;d->error=g->error;
}
static int issue(AhvLockdownConnectGate *g,AhvLockdownConnectDecision *d,uint32_t action)
{
    if(g->sequence==UINT32_MAX)
        return fail(g,AHV_LOCKDOWN_CONNECT_FAULT_TICKET,AHV_LOCKDOWN_CONNECT_IO);
    g->pending_ticket=++g->sequence;g->pending_action=action;
    d->action=action;describe(g,d);return 0;
}
int ahv_lockdown_connect_gate_init(AhvLockdownConnectGate *g,uint32_t generation,
                                  uint64_t now,uint32_t frequency)
{
    if(!g || !generation || frequency!=AHV_LOCKDOWN_CONNECT_FREQUENCY)
        return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    if(g->initialized==INITIALIZED) {
        if(g->phase!=AHV_LOCKDOWN_CONNECT_CANCELLED)return AHV_LOCKDOWN_CONNECT_BUSY;
        if(generation==g->generation)return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    }
    clear(g,sizeof(*g));g->start_tick=g->last_tick=now;
    g->initialized=INITIALIZED;g->generation=generation;g->phase=AHV_LOCKDOWN_CONNECT_WAIT;
    return 0;
}
int ahv_lockdown_connect_gate_step(AhvLockdownConnectGate *g,
    const AhvLockdownConnectInput *in,AhvLockdownConnectDecision *d)
{
    if(!g || !in || !d)return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    clear(d,sizeof(*d));
    if(g->initialized!=INITIALIZED)return AHV_LOCKDOWN_CONNECT_NOT_READY;
    if(in->generation!=g->generation || in->listener_ready>1 || in->admission_on>1 ||
       in->soft_attached>1 || in->controller_connected>1 || in->connection_uncertain>1)
        return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    describe(g,d);
    if(g->phase==AHV_LOCKDOWN_CONNECT_CANCELLED)return AHV_LOCKDOWN_CONNECT_NOT_READY;
    if(g->error)return g->error;
    int rc=clock_check(g,in->now,in->frequency);
    if(rc) {describe(g,d);return rc;}
    if(in->connection_uncertain || in->soft_attached!=in->controller_connected) {
        rc=fail(g,AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION,AHV_LOCKDOWN_CONNECT_IO);
        describe(g,d);return rc;
    }
    if(in->listener_ready && !g->listener_observed) {
        g->listener_observed=1;
        if(in->soft_attached || g->pending_action==AHV_LOCKDOWN_CONNECT_ON)
            g->recycle_required=1;
    }
    if(!g->listener_observed && in->now-g->start_tick>=AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS)
        g->timed_out=1;
    if(g->pending_ticket) {
        d->desired_softconnect=g->pending_action==AHV_LOCKDOWN_CONNECT_ON;
        d->held=!d->desired_softconnect;describe(g,d);return 0;
    }
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
    if(g->phase==AHV_LOCKDOWN_CONNECT_OPEN && in->soft_attached && in->admission_on &&
       g->first_attach_seen && !g->recycle_required &&
       g->timed_reconnects<AHV_USB_LOCKDOWN_TIMED_RECONNECT_LIMIT &&
       in->now-g->last_attach_tick>=
           (uint64_t)AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS*AHV_LOCKDOWN_CONNECT_FREQUENCY) {
        ++g->timed_reconnects;g->recycle_required=1;g->recycle_completed=0;
    }
#endif
    if(g->phase==AHV_LOCKDOWN_CONNECT_SETTLE) {
        if(in->soft_attached) {
            rc=fail(g,AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION,AHV_LOCKDOWN_CONNECT_IO);
            describe(g,d);return rc;
        }
        uint64_t settle=AHV_LOCKDOWN_CONNECT_SETTLE_TICKS;
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
        /* Timed host retry keeps actual electrical OFF for250ms, without a
         * blocking wait; initial early-attach repair retains its20ms policy. */
        if(g->timed_reconnects)settle=UINT64_C(6000000);
#endif
        if(in->now-g->detached_tick<settle) {
            d->held=1;describe(g,d);return 0;
        }
        g->phase=AHV_LOCKDOWN_CONNECT_OPEN;
    }
    if(g->listener_observed || g->timed_out)g->phase=AHV_LOCKDOWN_CONNECT_OPEN;
    uint32_t open=g->phase==AHV_LOCKDOWN_CONNECT_OPEN;
    if(g->recycle_required) {
        g->recycle_required=0;g->recycle_started=1;
        if(in->soft_attached) {
            d->held=1;rc=issue(g,d,AHV_LOCKDOWN_CONNECT_OFF);
            describe(g,d);return rc;
        }
        /* An actual ordinary disconnect already provided OFF. It still gets
         * a conservative interval, but no second disconnect is fabricated. */
        g->phase=AHV_LOCKDOWN_CONNECT_SETTLE;g->detached_tick=in->now;
        d->held=1;describe(g,d);return 0;
    }
    d->desired_softconnect=open && in->admission_on;
    d->held=!d->desired_softconnect;
    if(d->desired_softconnect!=in->soft_attached)
        rc=issue(g,d,d->desired_softconnect?AHV_LOCKDOWN_CONNECT_ON:AHV_LOCKDOWN_CONNECT_OFF);
    describe(g,d);return rc;
}
int ahv_lockdown_connect_gate_complete(AhvLockdownConnectGate *g,
    uint32_t generation,uint32_t ticket,uint64_t now,
    uint32_t soft_attached,uint32_t controller_connected,
    uint32_t connection_uncertain,int operation_rc)
{
    if(!g || !ticket || soft_attached>1 || controller_connected>1 || connection_uncertain>1)
        return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    if(g->initialized!=INITIALIZED)return AHV_LOCKDOWN_CONNECT_NOT_READY;
    if(generation!=g->generation || ticket!=g->pending_ticket)
        return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    if(g->error)return g->error;
    int rc=clock_check(g,now,AHV_LOCKDOWN_CONNECT_FREQUENCY);if(rc)return rc;
    if(operation_rc)return fail(g,AHV_LOCKDOWN_CONNECT_FAULT_OPERATION,operation_rc);
    uint32_t on=g->pending_action==AHV_LOCKDOWN_CONNECT_ON;
    if(connection_uncertain || soft_attached!=on || controller_connected!=on)
        return fail(g,AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION,AHV_LOCKDOWN_CONNECT_IO);
    g->pending_ticket=0;g->pending_action=AHV_LOCKDOWN_CONNECT_NONE;
#ifdef AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS
    if(on) {
        if(!g->first_attach_seen) {g->first_attach_tick=now;g->first_attach_seen=1;}
        g->last_attach_tick=now;
    }
#endif
    if(!on && ((g->recycle_started && !g->recycle_completed) || g->recycle_required)) {
        g->recycle_started=1;g->recycle_required=0;
        g->phase=AHV_LOCKDOWN_CONNECT_SETTLE;g->detached_tick=now;
    } else if(on && g->recycle_started)g->recycle_completed=1;
    return 0;
}
int ahv_lockdown_connect_gate_cancel(AhvLockdownConnectGate *g,uint32_t generation)
{
    if(!g || !generation)return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    if(g->initialized!=INITIALIZED)return AHV_LOCKDOWN_CONNECT_NOT_READY;
    if(generation!=g->generation)return AHV_LOCKDOWN_CONNECT_ARGUMENT;
    if(g->pending_ticket)return AHV_LOCKDOWN_CONNECT_BUSY;
    g->phase=AHV_LOCKDOWN_CONNECT_CANCELLED;return 0;
}
#endif
