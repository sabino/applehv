# 7E18 USB IRQ integration: exact dispatcher and workloop boundary

Read-only design, 7 October 2026. No driver/profile edits, builds or hardware
access. Numeric firmware inspection and fresh loaded-profile comparisons are
in `work/usb-irq-plan-20261007-001/`. Implementation waits for root's calibrated,
complete host/device observation; this document does not establish a lost IRQ.

The later [quiet trial](7e18-usb-quiet-findings.md) verified address62 and a
successful addressed descriptor. Its first fatal fault is the post-STALL
configuration guard, so the owner's conditional fast-address IRQ route is not
triggered. Retain this as a contingency; it does not describe an installed
interrupt adapter. If the condition later recurs, the owner's direct verified
FADDR commit at status completion supersedes the mask/wake-only first step
below and requires the indexed-access and exactly-once ownership proof.

The closed [observe1 analysis](7e18-usb-observe1-findings.md) proves that the
laptop received the authentic 18-byte first descriptor. SET_ADDRESS 41 was
staged, status-IN was issued, and the adapter did not commit FADDR before the
next reset. Its missing addressed-phase URBs and host clock-domain mismatch
prevent an exact wire-cause or per-attempt timing claim. The useful next
boundary is status completion/address commit, rather than another FIFO repair.

## Current loaded route

The original kernel is SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
`iphone313-emmc-usb-observe1/module.bin` is 65,536 bytes, SHA-256
`9f547fae5533f572862b6d76874271baba35c35329e643b9bcda3ea4fbf1d63d`.
It has the timer6 ARM dispatcher at `0xc080036c`, state at `0xc0800940`.
Fresh comparison proves its 44-byte routing prefix and 28-byte unexpected
footer match timer6 (SHA-256 `137a843d…20fbd51`, `c061e047…0347ec`).

`_fleh_irq`, ARM `0xc0068450`, saves the interrupted register state, enters
the IRQ stack with IRQ masked, increments thread interrupt nesting at
`r9+0x33c`, and sets `cpu_data+0x88` to the saved frame. It calls
`cpu_data+0xa4`, passing `+0xb0/+0xb4/+0xa8/+0xac` in r0–r3, then clears the
frame/nesting and performs its original return/AST handling. Original
`ml_install_interrupt_handler`, Thumb `0xc0069749`, sets those slots and
`cpu_data+0x1c=1`. Both regions still match the actual loaded kernel.
Keep r9, incoming masks, the callback ABI and original exception return.
IRQ-enabled CPSR alone is insufficient: the native normal-thread admission
also uses Thumb `ml_at_interrupt_context=0xc0069649`.

The dispatcher reads GICC IAR once at `+0x0c`, retains the full word, and
routes low ten bits: PPI30 masks CNTP, EOIs the full IAR at `+0x10`, sets
`cpu_data+0x64=-1` and pending-clock bit `+0x30:0`, then calls the finite
watchdog wrapper at `0xc0801140`. SGI1 calls `0xc00623f0` and then EOIs.
Spurious1023 returns without EOI. Every other ID records failure and WFE;
**103 is not dispatched today**. Preserve the timer/watchdog and SGI arms.

The A64 declares MUSB level-high SPI71, absolute INTID103, at PA `01c19000`.
[Pinned DTS](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi).
GICD/GICC are `01c81000/01c82000`. Derived ID103 fields are:

| Field | Distributor offset / field |
| --- | --- |
| group | `008c`, bit7 |
| enable / disable | `010c` / `018c`, bit7 |
| pending / active readback | `020c` / `030c`, bit7 |
| priority / CPU target | byte `0467` / `0867` |
| configuration | `0c18`, bits15:14; level encoding0 |

Before enabling, require implemented ID103, CPU0 ownership/target, usable
Group1, permitted priority, live enabled interfaces and the existing combined
EOI mode. Preserve adjacent fields; never clear unrelated pending/active IDs.
Nonsecure group-register reads cannot independently prove secure group
assignment. If inaccessible or incompatible, fail closed and park rather than
adding firmware/security-state changes. Mask the level before full-IAR EOI so
unserviced MUSB status cannot immediately storm. This follows the
[GICv2 specification](https://documentation-service.arm.com/static/5f8ff21df86e16515cdbfafe)
register/EOI/security model; current native code writes interface CTLR1.

## Existing exact-build normal workloop

`native_publication.c:action` checks the started controller's enabled command
gate at object `+0x50`, verifies its attached loop, and calls gated runAction
at Thumb `0xc018a5cd`. `native_timer.c:timer_action/callback_action` already
use that same retained loop and normal context. Same-loop recursive delivery
allows the PIO sinks to reenter this gate; it does not permit hard-IRQ entry.

The smallest existing firmware wake candidate is **provider-null
IOInterruptEventSource**, attached once to that loop. These are callable
pointers, with Thumb tags, freshly inspected from the original image:

| Operation | Pointer | Actual contract |
| --- | --- | --- |
| interrupt source factory | `c0189e95` | `(owner, action, provider, index)`; allocation `0x3c` |
| source init | `c018a095` | null provider skips Apple interrupt registration; provider `+24=0`, index `+28=-1` |
| normalInterruptOccurred | `c0189e25` | `(source, refCon, service, index)`; increments producer `+2c`, signals attached loop |
| source signalWorkAvailable | `c0189aa9` | reads attached loop `+18`, calls loop slot `78` |
| loop signalWorkAvailable | `c01897c5` | IRQ-save, loop `+14` spin lock, work flag `+1c`, thread wake, unlock/IRQ restore |
| interrupt checkForWork | `c018a039` | action `(owner, source, signed count)`; snapshots producer and updates consumer `+30` after action |
| loop runEventSources | `c0189815` | closes loop gate, calls source slot `50`, opens gate |
| attach / remove | `c01891e7` / `c0189205` | existing loop slots `60/64`, normal-thread operations |

The interrupt vtable address point is `c01fafbc`; slots `50/7c/90` contain
`c018a039/c018a095/c0189e25`. Its guarded 176-byte prefix SHA-256 is
`19d3f5bad5453cf4b786f5b04b1d3e0dea5adfc0c6c1a88f0fd6aeb6f088452b`.
The loop address point is `c01fadcc`, slot78 `c01897c5`.
Proposed code guards are full bounded regions, not just entries: loop signal
80B CRC `090b9354`, source signal14B `45d39b77`, normal interrupt20B
`3023207f`, factory84B `a9eea4ab`, init180B `3145aa6f`, check92B `4100e088`.
These are static bindings, not a runtime execution/teardown acceptance.
[Apple event model](https://developer.apple.com/library/archive/documentation/DeviceDrivers/Conceptual/IOKitFundamentals/HandlingEvents/HandlingEvents.html).

Allocate/retain/attach and validate owner/action/enabled/loop/vtable in normal
thread context before routing103. The front half may only mask103, timestamp,
mark original pending state, retire its full IAR and signal this verified source.
No family completion, command gate, cable/RSB check, timer rearm, logger or
allocation in hard IRQ. The gated action performs the existing transport work.
Software submissions must also schedule service: a response queued after its
SETUP IRQ must not wait for another bus edge. Counts are wake hints, not ACKs.

## Latch and FADDR ownership

`native_transport.c:poll_action` is reached through the retained controller
gate. `musb_pio.c:ahv_musb_pio_poll` alone reads INTRUSB8 `+4c`, INTRTX16 `+44`,
INTRRX16 `+46` and explicitly acknowledges their captured bits. Preparation
also drains old status before connection. Sunxi uses explicit status writes;
do not import generic MUSB read-to-clear semantics.
[Pinned sunxi ISR/layout](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c).

The smallest first integration keeps that sole latch owner: mask/wake without
consuming MUSB latches in IRQ; gated service drains them, prioritizes real reset
over obsolete TX/RX, checks for new work while masked, then reenables103.
Test the masked-arrival and reenabling races. If immediate snapshots prove
necessary, replace both paths with one explicit IRQ-to-gate snapshot handoff;
do not independently reread/ACK in the old poll or OR across reset generations.

FADDR8 `+98` is indexed. `set_address` saves INDEX, selects EP0, writes and
reads back FADDR, then restores INDEX. Neither it nor existing selected CSR
helpers locally mask IRQ; an IRQ reader selecting EP0 would race an interrupted
banked transaction. Keep INDEX/FIFO/CSR/FADDR access in the gated owner first.
`apply_address` requires the exact staged value and a genuine status-ACK window
(or reset). `ep0` opens that window only while `sink.ack_in` completes the real
pending status request; pending plus TX IRQ plus TX-ready clear is insufficient
while STATUS_IN DATAEND remains set. Stock completion calls the existing
controller `hook_apply`; hard-IRQ signaling must preserve that contract.

If calibrated evidence demonstrates that the gated status path cannot commit
the address in time, a fast native hardware ownership handoff is a **separate
unclosed design**. It needs current-generation reset/status/CSR proof, exclusion
from every indexed transaction, and exactly-once reconciliation with stock
completion. Writing staged41 on a generic IRQ or staging event is unsafe;
neither a status command nor a received first descriptor proves that ACK.

## Smallest acceptance gate

First fixture: original dispatcher103 mask/full-IAR EOI/wake, preserving PPI30,
SGI1, r9, saved masks and spurious behavior; real source producer/consumer
delivery under the existing gate; masked arrival/rearm, queued response wake,
reset+TX coalescence, stale generation, pending status DATAEND, nested stock
abort/resubmit and stopping while a callback waits. Assert zero family/INDEX
operations in IRQ and exactly-once captured-latch/transfer consumption. Failure
or unavailable group/wake ABI keeps103 masked. Cancel/removal is not a join;
retain source/owner/loop/module/MMIO/leases through watchdog recovery.

Only after calibrated host observation and exact source/default-byte/ARM
closure guards pass: one existing 16s/120s RTC-F RAM-COW trial, continuous UART
and complete host capture. Require measured103 front-half and gated-action
timestamps, actual normal/interrupt context, no storm, status completion followed
by verified nonzero FADDR before addressed GET_DESCRIPTOR, then laptop lsusb.
Report latency distributions, genuine failures and full automatic Jumpdrive /
protected readback recovery. A wake callback or FADDR write alone is not USB
enumeration, pairing or AFC acceptance.
