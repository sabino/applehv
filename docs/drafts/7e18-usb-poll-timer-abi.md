# 7E18 USB polling timer and timeout ABI

Read-only static inspection, 7 October 2026, for AHV-036. This document used the preserved iPhone1,1 7E18 kernel and existing Ghidra analysis, with no device, UART, profile, or driver edits. It records original ABI descriptions and numeric bindings; extracted instructions and decompilation remain in ignored work files.

The exact input is `work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`, SHA-256 `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`. The existing program is `/kernel.independent.macho-f13200`. Private receipts are under `work/usb-device-unattended-20261007-001/abi/`: `timer-static-receipt.json`, `timer-bounded-disassembly.txt`, `timer-ghidra-bounded.json`, and `timer-binding-guards.json`. The bounded reader derives ARM/Thumb state from Mach-O `N_ARM_THUMB_DEF`, rather than the address alone.

## Result and execution context

A stock **IOTimerEventSource attached to the original controller's existing family workloop** can provide a normal-thread, serialized PIO poll. A relative 1 ms timer is a scheduling request, not a guaranteed 1 kHz execution rate. Its action must rearm the one-shot source while the driver remains active, with a finite amount of work per call. Apple's timer and event documentation confirms the one-shot API and scheduler limitations. [Timer API](https://developer.apple.com/documentation/kernel/iotimereventsource), [event handling](https://developer-mdn.apple.com/library/archive/documentation/DeviceDrivers/Conceptual/IOKitFundamentals/HandlingEvents/HandlingEvents.html).

**This build does not require the action to run on `IOWorkLoop::getThread()`.** Its timer `checkForWork` at `0xc018b9a8` simply returns false. Factory initialization selects a `thread_call` callback, `timeoutAndRelease` at `0xc018bf04`, through `setTimeoutFunc` at `0xc018bbd8`. The callback acquires the attached workloop's gate, validates the action and timer generation, invokes `(owner, timer)`, releases the gate, then balances its temporary timer/workloop references. Consequently `inGate()` can be true while `onThread()` is false. The published [timeout contract](https://developer.apple.com/documentation/kernel/iotimereventsource/1809663-timeout) likewise describes gating the action; the exact worker and generation behavior here comes from the firmware.

Use normal thread context with IRQs enabled for allocation, source attachment, removal, and gated PIO delivery. IRQ-enabled CPSR alone does not establish that a caller is outside interrupt context: this build exposes `ml_at_interrupt_context` at callable Thumb address `0xc0069649`, which checks the actual interrupt-stack range. A hard interrupt may record latches and schedule normal-thread work, but must not enter blocking workloop gates or stock request completions. The original timer action should allocate no new polling buffers, perform no waits, and avoid per-packet UART logging.

## Exact entry points and calling conventions

Addresses in this table are **callable pointers**, including the Thumb bit. Slots are byte offsets from an actual object's vtable address point. These are 32-bit AArch32 APIs; `unsigned long` and pointer arguments are one word.

| Operation | Callable address / slot | Contract |
| --- | --- | --- |
| Timer factory | `0xc018bc5d`, Thumb | `timerEventSource(owner, action)` returns an initialized object or null. Allocation size is `0x34`. No modern options argument or smart-pointer return. |
| Timer action | Original function pointer, preserving its mode bit | `void action(void *owner, void *timer)`: `r0=owner`, `r1=timer`. The factory receives owner in `r0`, action in `r1`. |
| Workloop add source | `0xc01891e7`, slot `0x60` | `(loop, timer)` returns IOReturn; use the same loop returned by the controller's owned `getWorkLoop`. |
| Workloop remove source | `0xc0189205`, slot `0x64` | `(loop, timer)` returns IOReturn; serialized through the loop's maintenance command gate. |
| Timer set relative milliseconds | `0xc018ba65`, slot `0x88` | `IOReturn (timer, uint32_t ms)`; converts the interval to a future absolute deadline. |
| Timer set relative microseconds | `0xc018ba79`, slot `0x8c` | `IOReturn (timer, uint32_t us)`; the actual scale is 1,000 ns per input unit. |
| Timer cancel | `0xc018bb5d`, slot `0xb4` | `void (timer)`; invalidates generation, calls `thread_call_cancel`, and clears its stored absolute deadline. It does not return a cancellation/drain result. |
| Timer disable / enable | `0xc018bb15` / `0xc018ba25`, slots `0x6c` / `0x68` | Disable invalidates pending callout generation and cancels it, then disables the event source. Enable attempts to reschedule a stored nonzero deadline. Cancel before enabling a source whose old deadline must not recur. |
| Event source get workloop | `0xc0189b97`, slot `0x74` | Borrowed loop pointer; check equality with the owned family loop after attachment. |
| Loop inGate / onThread | `0xc0189335` / `0xc018934d` | Distinct predicates: recursive gate ownership by current thread versus equality with the loop's own thread. |
| Loop runAction | `0xc018926f`, slot `0x90` | `(loop, action, owner, a, b, c, d)`; closes the loop gate, calls `IOReturn action(owner,a,b,c,d)`, then opens it. |
| Family command gate runAction | `0xc018a5cd`, gate slot `0x84` | `(gate, action, a, b, c, d)`; action receives the gate's real owner and the four arguments. Keep this gate attached and enabled. |

The timer vtable symbol is `0xc01fb664`, with object address point **`0xc01fb66c`**. Workloop and command-gate address points are `0xc01fadcc` and `0xc01fb0cc`. Do not confuse symbol headers with virtual slot zero.

Verify the factory's actual postconditions before arming: correct owner/action (`+0xc/+0x10`), enabled byte (`+0x14`), attached loop (`+0x18`), nonnull callout (`+0x24`) and nonnull expansion data (`+0x30`). The inspected init checks callout allocation but does not separately reject a failed expansion-data allocation. The selected `timeoutAndRelease` callback dereferences that expansion data; a nonnull factory return alone is insufficient for safe admission.

The milliseconds wrapper reads its scale literal at `0xc018ba74`: **1,000,000 ns**, then enters `setTimeout(interval, scale)` at `0xc018bdec`. That path calls `clock_interval_to_deadline` at `0xc001ac00`, which converts the interval using `clock_interval_to_absolutetime_interval` and adds `mach_absolute_time`. Scheduler ticks use 10,000,000 ns here; a timer tick is not a PinePhone 24 MHz counter tick. Prefer `setTimeoutMS(timer,1)` over guessed raw deadlines. Success can still mean no callout was queued if no loop is attached or the source is disabled; verify the attachment, enabled state, and actual callback count.

## Recursion when PIO polling is already gated

Nested native sink APIs are compatible with this loop's locking. `IOWorkLoop::closeGate` at `0xc0189314` uses `IORecursiveLockLock` at `0xc017511c`; the lock stores current-thread ownership at `+8` and depth at `+0xc`. A same-thread acquisition increments depth at `0xc017513c` instead of acquiring the underlying mutex again. `IORecursiveLockUnlock` at `0xc01750c0` releases the mutex only when the depth reaches zero. `IOCommandGate::runAction` closes this same loop gate through `IOEventSource::closeGate`, so an outer gated PIO action may call `next_in`, ACK, OUT, control, cancel and halt-clear sink APIs which enter the family gate again.

This proves recursion for **the same live loop**, not arbitrary nested gates. Validate that both the timer and the controller's command gate refer to the owned loop. A disabled command gate called from a thread-call worker can sleep in its `runAction` path; `onThread()` is not a substitute for the enabled-source check. Do not disable or detach the family gate while polling continues, and do not add a second thread which touches MUSB's indexed register window outside this serialization. Existing PHY/clock lease critical sections must restore IRQ state before entering stock sink calls.

## Ownership, cancellation and stopping

`IOEventSource::init` at `0xc0189b1e` stores the owner at `+0xc` **without retaining it**. The factory's reference belongs to the original provider. Workloop `_maintRequest` at `0xc01895ec` retains a source when adding it, installs its borrowed loop pointer, and links it into the source list. Removal unlinks it, calls `setWorkLoop(NULL)`, clears its next link, then releases the loop's source reference. That source method disables the timer before clearing the borrowed loop pointer.

For a scheduled call, `wakeAtTime(UnsignedWide)` at `0xc018bf60` temporarily retains **the timer and loop**, stores the scheduled loop and a new generation in expansion data at `+0x30`, and calls `thread_call_enter1_delayed`. Replacement/cancellation balances references for callouts actually removed; a worker already dispatched keeps its references until `timeoutAndRelease` returns. Cancellation is not a synchronous join. `thread_call_free` at `0xc002aa80` can return false while its internal pending count is nonzero; the timer free path ignores that return. Do not invoke free or mutate its internal callout fields to force teardown.

Recommended original lifecycle: allocate and attach once after family start; keep the owner and state alive; arm only after normal-thread transport initialization. Under the same gate, stop admission and set a stopping flag, prevent rearming, disable/cancel the owned timer, remove it, then release the creator's timer reference. Retain owner/loop/MMIO/lease state until any already-dispatched action and stock request callbacks cannot use it. A measured action-active count is useful but does not alone describe workers waiting for the gate. For the current retained-controller trial design, keep ownership until watchdog recovery rather than claiming an unproven complete teardown. Timer removal does not drain Mux/PTP's separate sources or replace the publication lifetime requirements.

## Real USB transfer timeout semantics

The stock request field **`+0x14` is milliseconds**. Family allocator `0xc047e1b4` stores its stack timeout argument there. Stock non-isochronous submit `0xc048ae60` loads it into `r1` at `0xc048af94` and calls its endpoint timer's `setTimeoutMS` slot `0x88` at `0xc048afa8`. A non-isochronous **IN** request with zero supplied timeout receives a 5,000 ms default; the original activation path `0xc048dc64` creates these timers for non-isochronous IN endpoints. The same evidence does not establish a separate default OUT timer policy.

The timer is armed when a request becomes the endpoint **queue head**, rather than for every request at enqueue time. Intermediate IN packets do not restart it. After real completion, the stock path cancels the old timer and rearms for the next head: IN `0xc048b6ec`–`0xc048b708`, OUT `0xc048bb84`–`0xc048bba0` if an endpoint timer exists. Stock timeout action `0xc048b88c` identifies the real endpoint by the timer object, then enters queue cancellation at `0xc048b490` with **`0xe0004051`**, the literal at `0xc048b928`. That path quiesces the hardware and detaches the actual queue before completing its members, preserving their measured byte counts. It can fail the whole endpoint queue, not merely remove an expired head.

For original native expiry, use the guest clock conversion APIs instead of assuming CPU-counter units: callable Thumb `clock_get_uptime=0xc001abd9`, `clock_interval_to_deadline=0xc001ac01`, `absolutetime_to_nanoseconds=0xc006b0f1`. Their underlying absolute representation is independent of the hardware poll interval. A proposed adapter may retain absolute deadlines or convert uptime to milliseconds consistently; it must choose one domain and handle overflow. The timer callback records real elapsed time, services actual ACK/OUT latches, then expires only the actual still-owned queue after real endpoint flush succeeds. Resolve ACK-versus-deadline ordering explicitly and preserve once-only completion through callback resubmission.

**The current generic `ahv_usb_expire` is not yet this stock contract:** it starts each deadline at submission and can remove an in-flight request without physical endpoint quiescence. Nonzero timeouts must remain honestly rejected until the native scheduler/transport expiry path is implemented and tested. Units are now proven; runtime scheduling, the IN zero-timeout default, OUT policy, whole-queue expiry, USB status mapping and failed-flush ownership still need implementation evidence. A timer firing or software deadline passing is never a successful transfer.

## Guards and first acceptance checks

Select only exact iPhone1,1 **7E18 + the full original kernel hash above**, then verify code fingerprints and runtime vtable slots before allocating or calling. Proposed numeric CRC-32 guards (not installed) are in the private guard receipt; representative full-function regions are:

| Untagged range start | Bytes | CRC-32 |
| --- | --- | --- |
| Timer factory `0xc018bc5c` | 64 | `3eb2066d` |
| setTimeoutMS `0xc018ba64` | 20 | `aabac072` |
| cancelTimeout `0xc018bb5c` | 64 | `e7fd0318` |
| disable `0xc018bb14` | 72 | `574dd103` |
| addEventSource `0xc01891e6` | 30 | `a33d6eea` |
| removeEventSource `0xc0189204` | 30 | `4cff05d4` |
| gate runAction `0xc018a5cc` | 236 | `c2f474fd` |
| timeoutAndRelease `0xc018bf04` | 92 | `54a1bb88` |

First synthetic checks should cover rearm/cancel/stop without allocation in the action, nested sink calls on the same gate, head-only deadlines, genuine flush failure retaining ownership, partial-count expiry, and callback resubmission. The first guarded hardware timer check should record IRQ/context predicates, `inGate`, both attached loop pointers, callback counts and interval distributions over a bounded window, then stop/cancel it and verify no further PIO/MMIO actions occur. Pairing throughput and deadline tests come after real enumeration. No timer callback rate, timeout behavior or physical teardown is claimed by this static draft.

## Original timer adapter checked offline

`native_timer.c/.h` now implement a guarded 1 ms one-shot on the actual retained
family workloop. The source obtains its real controller/loop through the gated
publication getter; it verifies enabled sources and loop equality before entry.
Callbacks poll real PIO and record interval buckets and callback duration.
A requested interval does not establish actual cadence or pairing throughput.

Forty-six UBSan scenarios exercise every fingerprint, real context admission,
recursive same-loop delivery and a dispatched worker waiting across cancellation.
The creator timer and explicit owner/loop references survive cancellation and
removal; cleanup deliberately returns BUSY until reboot. Transfer timeout
quiescence remains unsupported. The guarded A53 closure has no imports and
fits 49,170 bytes. Full checks pass 65 CTests / 729 Python tests, zero skips.
[Software validation](../../validation/pinephone-usb-timer-software-2026-10-07.json).
No phone timer callback has been measured yet.
