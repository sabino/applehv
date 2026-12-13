/* SPDX-License-Identifier: MIT */
#ifndef AHV_USB_LOCKDOWN_CONNECT_GATE_H
#define AHV_USB_LOCKDOWN_CONNECT_GATE_H
#include <stdint.h>

/* Trial policy only. The exact 7E18 integration must compile this opt-in and
 * serialize init/step/complete/cancel on the ordinary controller workloop.
 * No function owns MMIO, a cable event, queues, or a clock/PHY reference.
 * listener_ready is the published result of a genuine kernel LISTEN census;
 * unknown is false. It is not a request to invent a listener or success.
 * admission_on is the original controller admission, before this policy.
 * soft_attached/controller_connected are real, consistent owner readbacks.
 * A lifetime generation changes only for a new transport, not on bus reset.
 */
#define AHV_LOCKDOWN_CONNECT_FREQUENCY 24000000u
#define AHV_LOCKDOWN_CONNECT_DEADLINE_TICKS UINT64_C(4320000000)
#define AHV_LOCKDOWN_CONNECT_SETTLE_TICKS UINT64_C(480000)
enum { AHV_LOCKDOWN_CONNECT_NONE=0, AHV_LOCKDOWN_CONNECT_ON=1,
       AHV_LOCKDOWN_CONNECT_OFF=2 };
enum { AHV_LOCKDOWN_CONNECT_WAIT=1, AHV_LOCKDOWN_CONNECT_OPEN=2,
       AHV_LOCKDOWN_CONNECT_SETTLE=3, AHV_LOCKDOWN_CONNECT_CANCELLED=4,
       AHV_LOCKDOWN_CONNECT_FAULT=5 };
enum { AHV_LOCKDOWN_CONNECT_FAULT_CLOCK=1,
       AHV_LOCKDOWN_CONNECT_FAULT_OBSERVATION=2,
       AHV_LOCKDOWN_CONNECT_FAULT_OPERATION=3,
       AHV_LOCKDOWN_CONNECT_FAULT_TICKET=4 };
enum { AHV_LOCKDOWN_CONNECT_ARGUMENT=-1, AHV_LOCKDOWN_CONNECT_BUSY=-2,
       AHV_LOCKDOWN_CONNECT_NOT_READY=-3, AHV_LOCKDOWN_CONNECT_IO=-5 };
typedef struct {
    uint64_t now;
    uint32_t generation,frequency,listener_ready,admission_on;
    uint32_t soft_attached,controller_connected,connection_uncertain;
} AhvLockdownConnectInput;
typedef struct {
    uint32_t action,ticket,desired_softconnect,held,timed_out;
    uint32_t listener_observed,recycle,settling,pending,cancelled,fault;
    int32_t error;
} AhvLockdownConnectDecision;
typedef struct {
    uint64_t start_tick,last_tick,detached_tick;
    uint32_t initialized,generation,phase,listener_observed,timed_out;
    uint32_t recycle_required,recycle_started,recycle_completed;
    uint32_t sequence,pending_ticket,pending_action,fault;
    int32_t error;
#if defined(AHV_USB_LOCKDOWN_TIMED_RECONNECT_SECONDS)
    uint64_t first_attach_tick,last_attach_tick;
    uint32_t first_attach_seen,timed_reconnects;
#endif
} AhvLockdownConnectGate;

/* The implementation is absent unless AHV_USB_LOCKDOWN_CONNECT_GATE=1.
 * The parent must keep all default call sites excluded too. Zero-initialize
 * caller-owned storage first. An active instance cannot be reinitialized.
 */
int ahv_lockdown_connect_gate_init(AhvLockdownConnectGate *,uint32_t generation,
                                   uint64_t now,uint32_t frequency);
int ahv_lockdown_connect_gate_step(AhvLockdownConnectGate *,
    const AhvLockdownConnectInput *,AhvLockdownConnectDecision *);
/* Each non-NONE decision is issued once, not retried on subsequent polls.
 * The actual owner applies the real lifecycle transition and acknowledges its
 * actual result/readback. Failed or uncertain hardware never becomes success.
 * The 20 ms OFF interval is an original conservative software policy, not a
 * claim of a MUSB electrical minimum or host-observed disconnect duration.
 * It begins only after a successful confirmed OFF, with no blocking wait.
 */
int ahv_lockdown_connect_gate_complete(AhvLockdownConnectGate *,
    uint32_t generation,uint32_t ticket,uint64_t now,
    uint32_t soft_attached,uint32_t controller_connected,
    uint32_t connection_uncertain,int operation_rc);
/* Cleanup still performs its original real disconnect/drain. This function
 * merely closes policy admission. It refuses an unacknowledged transition.
 */
int ahv_lockdown_connect_gate_cancel(AhvLockdownConnectGate *,uint32_t generation);
#endif
