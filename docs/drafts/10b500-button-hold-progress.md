# 10B500 virtual P/H Buttons progress

Date: 7 October 2026. AHV-058. QEMU only; original iPhone2,1 / 10B500
kernel and tree, unchanged pinned QEMU executable/source. No phone, disks,
network, Apple userland, CPU clock or signature/FairPlay changes.

The original two-input frontend now reads the actual existing virtual **P/H**
bridge and reaches the preserved stock Buttons HID update and keyboard
dispatch path. Both press and release passed for P and H. The full stock
five-input GPIO contract is still rejected; no values are invented for Volume
or the ringer switch. Delivery uses normal software timers and a workloop,
not a physical GPIO interrupt.

The first boot advances beyond the prior `function-button_hold` panic. The
next genuine failure is mandatory `function-clock_gate` in
`AppleS5L8920XIO::start`, caller `0x80787c77`. It remains a non-fallback
creation error and null object. No successful Samsung MMIO response or dummy
clock function was added. Stock CPU-idle allocation and CPU setup were actually
observed before that failure.

## Original frontend contract

[`native.c`](../../platform/native/ios6-10b500-buttons/native.c) retains the
stock Buttons class/metaclass/constructor and calls the exact inherited HID
handle-start/open/close/stop and preserved stock HID-update methods. Its own
private table exposes two names, `hold` and `menu`, with the P/H software
source explicitly recorded in service metadata. The original provider remains
honestly unable to create unowned GPIO functions or interrupts.

The bridge mask and change counter are read with a bounded consistent
snapshot. Only bits zero and one are admitted; any other asserted bit or
unknown input fails. A 5 ms software timer observes modeled transitions and
starts the stock 14 ms settling interval. The delayed callback samples the
actual source again. New transitions restart that interval. No poll latch or
saved mask is treated as an interrupt or successful hardware operation.

Enable/disable cancels both timers and invalidates pending delivery. Cleanup
first makes callbacks inactive under the workloop gate, cancels/removes event
sources, then releases timers and loop before restoring the original table.
Partial-start failures follow the same cleanup. The bridge mapping is retained
for the kernel lifetime; no unmap ABI or ordinary PMGR unload is claimed.
Five focused tests include actual original C policy/native lifecycle fixtures
with AddressSanitizer and UndefinedBehaviorSanitizer, exact Thumb branch and
staging guards, and actual ARM linkage. Host fixtures are synthetic evidence;
the following runs establish guest execution separately.

## Executable and data admission

The measured accepted PMGR payload remains byte-identical: 1,646 bytes,
SHA-256 `df64c7a9733e5b998f84e80f3d4d2076abf242236edaf2b2da21e500d1ad5db3`.
The new original payload occupies 2,012 bytes inside its already replaced
3,496-byte executable tail beginning `0x80789300`; SHA-256
`efd6134d259e8b09e305958cb32e9693e7fc24dfe2ff96b0303442a88c4d5a2c`.
This includes literal pools, read-only data and fail-closed padding. Data stays
at `0x81002000..0x810023f0` within the existing reserved data area, without
changing memory permissions or overlapping timer/GPIO/PMGR contexts.

Dormant original PMGR vtable targets **do exist in that tail**. The accepted
active PMGR private table closes those methods, but partial failure/teardown
can restore the original table. Every identified old entry therefore retains
its existing `UDF` halfword; new functions and their literal pools fit between
those entries. Unexpected dispatch through an old entry retains its former
explicit fault instead of landing in Buttons code. This does not prove a
complete indirect call graph or full PMGR lifecycle/unload.

Staging guards the original whole kernel, exact Buttons handle-start preimage,
original vtable/HID-update ranges, accepted PMGR prefix and unused padding.
The only deltas from the retained accepted PMGR kernel are the four-byte
handle-start branch and the new original payload. All other kernel bytes,
and the tree, bootargs, initializer and zero data module, compare identical.
The final frozen recipe rebuild produces the identical guest payload. Inputs
and existing outputs remain unchanged.

## Actual bounded runs

* `buttons-publication-001` built/staged but did **not** execute a guest:
  the sandbox denied its local QMP socket. That failure is retained separately.
* `buttons-publication-002` ran diskless through the two-input preparation,
  actual initial released-state reads, CPU-idle allocation/setup and the genuine
  next clock-gate panic. The ordinary timer progressed. It stopped on that panic.
* `buttons-stimulus-001` repeated the exact same immutable prepared assets.
  Real QOM masks `1 → 0 → 2 → 0` were set/read back, then the guest's preserved
  stock HID update returned with states `1 → 0 → 2 → 0`. The runner stopped
  after all four stimuli, before a panic. The retained trace also reaches stock
  keyboard dispatch `0x8076bad8`. This is not user-client or UI acceptance.

Reports, hashes, exact commands and admission proof are retained privately under
`work/ios6-qemu-20261007-001/buttons-contract-001`,
`work/ios6-qemu-20261007-001/buttons-publication-002` and
`work/ios6-qemu-20261007-001/buttons-stimulus-001`.
The integration receipt is `buttons-contract-001/integration-receipt.json`.
No helper commit was made; the main agent owns repository-wide verification.

## Remaining boundary

There is no normal Darwin startup banner, root/BSD/launchd, clean stock reset,
physical button/IRQ, downstream HID client, independently queried stock
registry publication or actual stock open acceptance. Panic metadata's Darwin
version is not the normal startup banner.

Read-only next-fault classification pins the arm-io eight-byte function record
(parent `0x0f000000`, tag `0x636c6b47`), first lookup `0x80787c62`, mandatory
null check and object field `+0x78`. The stock factory selects a 28-byte function;
its execute forwards the caller's `r1/r2` to the real performance-provider slot
`0x3c8`. That provider operation and Apple clock identifiers need a truthful
admitted A64/QEMU CCU gate/readback/lifetime contract. They are not implemented
by CPU idle policy. This frontier is parked, without pruning the consumer or
adding a success stub, while the main task continues USB on 7E18.
