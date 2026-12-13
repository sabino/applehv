# 7E18 trial input admission and retained quiescence

Read-only exact-build inspection, 7 October 2026. No input source, accepted
profile, build, device, UART, staging or automount changes were made. The private
receipt is `work/input-trial-quiescence-20261007-001/receipt.json`; extracted
instructions and Ghidra output remain there. This narrows the parent-lifetime
gap in the [sensor admission audit](7e18-sensor-unattended-admission.md).

## Finding

**A trial-only closing/admission/acknowledgement protocol can make the input
poller's admitted hardware work quiescent without a synchronous thread-call
join.** It must retain the call allocation, callback code, state and any required
service/module/mapping references until whole-system watchdog reset. Late
dequeued callbacks must check sticky closing before dereferencing hardware or
services. No reopening or teardown of that retained state is admitted.

This is a feasible original design, not an implemented or physically accepted
parent protocol. Current input does not provide it. Sensor hardware recovery may
proceed only after admitted work acknowledges completion and the existing sensor
stop/report proves restoration. A zero count does not prove every worker has
returned, permit freeing its dependencies, or establish production shutdown.

## Actual firmware cancellation and dispatch

The preserved iPhone1,1 7E18 kernel is
`work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`,
7,942,144 bytes, SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
The existing read-only Ghidra program is `/kernel.independent.macho-f13200`.
ARM/Thumb state was checked against Mach-O `N_ARM_THUMB_DEF`; callable pointers
below include the Thumb bit. The conclusions come from this firmware's bounded
control flow, not a modern XNU API assumption.

| Operation | Callable pointer | Measured contract |
| --- | --- | --- |
| `thread_call_allocate` | `0xc002aad1` | `r0=callback`, `r1=param0`; returns a 32-byte allocated call or null. Stores raw pointers, with no service-object retain. |
| `thread_call_enter_delayed` | `0xc002ae39` | Existing input uses three word arguments: `r0=call`, `r1=deadline_low`, `r2=deadline_high`. Stores zero `param1`. Return is whether the call previously belonged to a queue. |
| `thread_call_cancel` | `0xc002afa9` | `r0=call`; removes queue membership under the stock queue lock, restores incoming IRQ-enabled state, returns previous membership as a Boolean. Does not wait for the callback. |
| `thread_call_free` | `0xc002aa81` | Returns false if the call's queue pointer at `+8` is nonzero; otherwise releases the object and returns true. No active-worker acknowledgement. Must not be used by the retained trial. |
| `call_entry_dequeue` | `0xc002ba5f` | Returns the old queue pointer and clears call `+8`; it does not mark active dispatch. |
| Actual worker | `0xc002ac8d` | Saves callback and both arguments, clears call `+8`, unlocks/enables IRQs, then invokes the saved callback. |
| `ml_at_interrupt_context` | `0xc0069649` | Tests the actual interrupt-stack range. IRQ-enabled CPSR alone is insufficient to establish normal thread context. |
| `clock_interval_to_deadline` | `0xc001ac01` | Existing interval/scale/output-pointer API; input requests 40 ms. |

The return from delayed entry is **not** an allocation/scheduling failure
indicator: false is also the normal fresh-enqueue case. Preserve the measured
three-word deadline contract; substituting an ordinary C `(pointer, uint64_t)`
signature can change register alignment. Cancellation false likewise means
unqueued, not joined. No `thread_call_cancel_wait` symbol or verified join ABI
was found in this kernel's symbol table; no claim is made about every possible
stripped private implementation.

The decisive normal worker path is `0xc002acce` (save callback), `0xc002acd0`
(save param0), `0xc002acd6` (clear call queue pointer), `0xc002acda` (save
param1), `0xc002acf8` (unlock), `0xc002acfe` (enable IRQs), and `0xc002ad06`
(invoke saved callback). Therefore both **cancel=false** and **free=true** can
occur while a worker already owns a callback that has not entered. Clearing a
queue pointer cannot be used as callback completion evidence.

The free check is specifically the **call's queue pointer**, not an in-flight
count. The separate group pending count is decremented during dequeue. This
clarifies the earlier pending-count shorthand in the
[USB timer ABI draft](7e18-usb-poll-timer-abi.md) without modifying that file.

## Exact original guards

Each SHA-256 below covers the original 16-byte prefix at the untagged address.
The private receipt also records bounded-region SHA-256/CRC-32, symbol scan and
focused disassembly. Regions including a literal pool are identified as such;
pool bytes are not treated as executed instructions.

| Entry | Prefix SHA-256 |
| --- | --- |
| cancel `0xc002afa8` | `6b1e8ea53923320b3df6eeb1a04bf20dc2917692fbefd1a03d085b2e7c8112cc` |
| free `0xc002aa80` | `f1ceea890b40fd6ce83195c3fb363f19ac453fafa210dafe937483de5ec601f9` |
| allocate `0xc002aad0` | `efa5bebdc6f200bfbd129491e887142fcc5bb854ad70e9891026492394398837` |
| delayed entry `0xc002ae38` | `a56ad72cb9056fd6e327fddbb631c3394becc419333b3f4ab2e4ed0ab2bb4841` |
| dequeue `0xc002ba5e` | `821046a8499ee6763215d9e676a3ea28820da05b84e22462ffc4f8f4d99adaa3` |
| worker `0xc002ac8c` | `994b27a219c1ef1342774017ad108af75ce6c2bf570da7432bba2de0bd62ace1` |
| interrupt predicate `0xc0069648` | `352c12447fe3742d83501a1cc785f54120236900297a216c7bef21a70382cd50` |
| interval conversion `0xc001ac00` | `43848a3bd0270a90091d6d2f223a59115455b7ce50692a2727b0e5df3406f954` |

Current [input bindings](../../applehv/input_bindings.py) admit exactly the
reviewed symbol set, including allocate/delayed entry/interval conversion but
no cancel binding. Any future cancellation entry needs an explicit **7E18
trial-only** guard path, original kernel identity and runtime code verification;
do not add a guessed address to every build or relax the existing schema.
4A102 addresses differ. No legacy binding or production input change is
required for this narrowly scoped design, so 4A102 cancellation was not audited.

## Current parent gap

In [native_buttons.c](../../platform/native/pinephone-xnu-input/native_buttons.c),
`button_poll` checks `native_power_stopping` once at entry when the USB-input
policy is compiled. It then runs the guarded trial at poll 300, calls the trial
poll hook while selected, ignores its return, performs normal input work and
unconditionally calls `arm_poll` at exit. No parent active count acknowledges
the hardware hook or final rearm.

`ahv_native_power_shutdown` invokes trial cleanup before camera shutdown and
before setting `native_power_stopping` under the PMIC guard. It never cancels
`poll_call`. A callback already executing can race cleanup or rearm, and a
dequeued late worker can enter the old open parent. `ahv_native_button_ready`
also allocates and initially arms the call outside such an admission protocol.
Final poweroff checks stopping and native USB-input restoration, without a
successful sensor-cleanup/report latch.

The raw allocator does not retain the global `button_service`. Existing static
storage and the absence of a local free are not a proof that the stock object's
owner cannot release it. An admitted callback must hold a reviewed retain or
have an explicit parent lifetime proof. Late rejected entries must return
before any service dereference. The retained call is never passed to free.

## Smallest safe original parent contract

Use a one-session, CPU0-only trial state with sticky closing, a checked
admitted-work count, recorded operation error and recorded cleanup result. All
admission/count/closing decisions use the same short IRQ-preserving metadata
guard. This design relies on the existing single-CPU route; it is not an SMP
lock. Reject foreign CPU or context before admitting work.

1. A callback first checks admission under the guard, before using service or
   hardware pointers. If closing, it returns through retained code/state with
   no trial access or rearm. Otherwise it increments the count with overflow
   protection, restores the caller's IRQ state, and enters the body. Cover the
   initial ready/allocation/arm lifecycle too, or prove it completed before any
   stop can begin. A shutdown-racing ready must not create a new call.
2. Keep the count through all admitted work, logging, stock calls and the final
   rearm decision **and queue operation**. Closing prevents a newly approved
   rearm. If closing races a previously approved rearm, count zero is withheld
   until that queue operation returns. Decrement with underflow protection
   only after the body is finished; subsequent epilogue uses retained metadata
   only and performs no service/hardware access.
3. Stop sets closing first under the guard, then leaves the guard. It can cancel
   queued work in normal thread context. If admitted work remains, return real
   BUSY promptly and retry from an independent normal thread after scheduling
   progresses. Never wait inside the admitted callback, with IRQs disabled, or
   while holding a family gate needed by an admitted worker.
4. After observing zero admitted work, cancel **again or for the first time at
   this point**. This final cancel catches a rearm that raced the earlier
   closing/cancel. No later callback can be admitted while closing is sticky.
   A dequeued late worker may still enter but can only take the denied path.
5. Run the bounded existing sensor stop/restore after that acknowledgement,
   require zero stop and its clean CLOSED report (no busy/owned/MPU/TWI/STOP or
   cleanup pending), and cache successful cleanup separately from hard sampling
   errors. Only that result may satisfy a trial final-halt gate. Failed or
   partial restoration retains claims and retry state. Do not translate
   cancellation membership, BUSY, a sampling error or a missing report into
   successful cleanup.
6. Retain the call allocation, callback/module text, BSS, report, references and
   mapped pages until the finite whole-reset boundary. Do not reopen admission,
   reset BSS, free the call or release dependencies. Count zero acknowledges
   admitted hardware work only: a callback can still be in its retained
   epilogue, and another saved worker can enter later.

The existing `native_power_lock` and sensor metadata guards preserve the
incoming CPSR IRQ mask and restore it before UART/stock calls. Their pattern
(`mrs`, mask IRQ, metadata only, `dsb`, restore CPSR) can be reused; `volatile`
alone does not synchronize ownership. A normal-thread admission must also
check SVC mode, IRQ enabled, CPU0 and the actual interrupt-stack predicate.
[native_timer.c](../../platform/native/pinephone-xnu-usb/native_timer.c)
already verifies the exact `ml_at_interrupt_context` code and checks SVC/IRQ
state. Sensor stream host tests inject these primitives; they do not prove a
new ARM parent protocol. No blocking stock queue operation, logger or MMIO
transaction belongs inside the new short parent metadata critical section.

This parent acknowledgement does not drain the separate USB family timer,
Mux/PTP sources, Camera workloop or stock request callbacks. They retain their
own gates, ownership and cleanup contracts. For a sensor-only trial disable the
old combined USB trial, as the previous admission audit requires.

## Required evidence before any new trial

The smallest new compiled fixture must model a worker dequeued before callback
entry; stop during admitted work or its own callback; a rearm racing the first
cancel; final cancellation after count zero; denied initial ready/rearm; checked
counter failure; retained service/state; failed cleanup retaining ownership;
and a clean cached restoration result before final halt. Check actual ARM
CPSR/context argument boundaries separately and confirm the disabled opt-in
build leaves accepted production payload hashes identical.

This audit reran no builds, tests, QEMU, repository audit or hardware. It inspected
the previously completed 65 CTest / 741 Python result only as existing primitive
provenance; that result does not test the proposed parent protocol. All 54 daily
production files were independently rehashed against their frozen receipt and
matched. The kernel, input sources and accepted originals remain unchanged.

Until implementation, fixtures, fresh exact slot/hook guards and the root's
profile dry-run/recovery checks pass, sensor admission remains parked. A later
unattended RAM-COW candidate must retain the early watchdog, finite 120-second
pet lease and RTC T/F recovery. A stuck callback or failed cleanup must preserve
its real failure and recover by reset; production boot/runtime watchdogs stay
off. This document records no physical samples, rotation acceptance or owner
test request.
