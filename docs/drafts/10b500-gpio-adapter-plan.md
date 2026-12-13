# 10B500: smallest honest GPIO publication plan

Date: 2026-10-07. AHV-058, QEMU only. This is a plan based on original
firmware, the retained NVRAM-omission trace and current device-model source.
No hook, external QEMU change, guest execution or phone access occurred.
The [GPIO frontier study](10b500-gpio-frontier.md) supplies the class ABI and
the proof against deleting only the GPIO node.

The next bounded candidate should replace the exact GPIO start with an
original A64 PIO provider, publish its function-provider identity and named
interrupt-controller interface, and reject every unsupported legacy function
or vector explicitly. Verify actual PH4 input/PH11 reset capabilities using
the existing shared backend. Initially publish **no supported legacy client
signal mappings**: those require a traced, explicit mapping to an implemented
device backend. A controller lookup succeeding must not make an unsupported
interrupt registration succeed.

This can remove the specific Samsung GPIO MMIO abort without inventing its
registers or claiming touch/buttons/PMU are ready. It is a publication gate,
not a promise of BSD. An IRQ-delivery gate comes afterwards: bounded polling
can use the existing QEMU pad model; hardware EINT needs a small separately
reviewed external model extension. Do not add an EINT model just to publish
the provider.

## New exact-build evidence: functions are created on demand

The original `AppleS5L8920XGPIOIC::start` calls ARMPlatform routine
`0x804ac6b0`. That routine obtains the provider phandle, creates symbol
`IOFunctionParent%08lX` and puts an empty `OSData` under that property on the
function provider. It does **not** enumerate or execute the 49 pin records.
Original service publication makes the property discoverable afterwards.

The client lookup at `0x804ac79c` reads one named record from its device,
checks its type and length, and constructs a property match for its parent.
It calls exported `IOService::propertyMatching` (`0x8024b2f4`) through the
stub at `0x804c41dc`, then `IOService::waitForService` (`0x80249e74`) through
`0x804c418c`, with no timeout argument. It next calls the parent's platform
function at `0x804ac836` and initializes the returned function object.

The previously unresolved creation symbol is **`newAppleARMFunction`**.
Initializer `0x804acd94` loads its string at `0x804c468a`, calls
`OSSymbol::withCStringNoCopy` and stores it to global `0x804d205c` at
`0x804acdaa`. GPIO platform dispatch compares that exact symbol before
checking the `0x4750494f` operation tag and constructing its GPIO-function
object. Creation is an API contract, not permission to report a missing pin
as functioning.

One error-code distinction is essential: at `0x804ac838..0x804ac866`, a
creation return of **`0xe00002c7` (`kIOReturnUnsupported`)** causes stock code
to allocate a generic `AppleARMFunction` fallback. An absent pin must instead
return a non-fallback failure, such as the measured `0xe00002bc` error status,
with a null function output. The client then receives no function object.
The interrupt-registration API has no such demonstrated creation fallback;
its unsupported status remains appropriate for unimplemented vectors.

## Which consumers are necessary?

| Gate / evidence | Required GPIO subset established so far |
| --- | --- |
| GPIO start through its own publication | Zero of the 49 **client** functions; start publishes the provider identity independently |
| Retained pre-abort demand | AppleM68Buttons reaches `function-button_%s` lookup at `0x8098865e`; five archived button records are eligible, but the first dynamic button name was not captured |
| Normal startup banner / BSD | No specific GPIO subset proven; do not infer that all 58 references are mandatory or that all can be ignored |
| Unmatched stock devices | None of the nine IRQ consumers proven unmatched by a retained registry capture; original personalities establish eligibility only |
| Native UART and timer | No GPIO requirement: current adapters use direct A64 UART and GIC PPI 30 |

The retained trace also reaches `function-backlight_enable` at call
`0x804bbdde`, and `function-cpu_idle` at `0x804ac1c8`. These are separate
platform-function demands, not proof that a GPIO client already succeeded.
The actual trace stops in the first GPIO register read before the final named
interrupt-controller registration. An instruction translation trace does not
contain the dynamic button-name argument or a complete registry.

Original `IOKitBSDInit` at `0x8027038c` loads `IOBSD` (`0x802b4d6e`), calls
exported `IOService::publishResource` at `0x80270396`, then returns zero. Its
inspected body contains no GPIO or calendar wait. `StartIOKit` has a direct
caller at `0x8027b944` and publishes the platform root asynchronously.
Two inspected `_version` references print diagnostic-style version metadata;
neither proves the normal startup banner's call chain. The first synchronous
pre-BSD platform/calendar waiter remains unknown. These limits prevent using
the full consumer list as a fabricated dependency order.

The archived inventory is still 49 functions on 24 nodes plus nine interrupt
parents on 27 total nodes. Private `consumer-admission-inventory.json` records
every path and count. There is no proposed pruning or change to any of those
records in the first publication candidate.

## First adapter: real PIO, bounded API, unsupported clients remain unsupported

Use a separate original module and exact-build binding table. Guard the
decoded kernel hash, GPIO slice/vtable/start footprint, provider identity,
controller-name symbol and object layout recorded by the frontier study.
Retain the current kernel entry/timer/UART/NVRAM changes byte for byte.
No Apple userland or signed root text is modified.

The original adapter needs the following responsibilities before publication:

1. Call the measured inherited start, establish a private context and map
   **A64 PIO `0x01c20800`, `0x400` bytes** through the real XNU I/O mapper.
   Do not map the provider's legacy Samsung `reg` or run its 368-word scan.
2. Reuse the checked `a64_pio.c` PH4 input and PH11 output routines, with
   explicit ownership of those pins. Verify actual mux/data transfers and
   preserve unrelated bits. A map/write/readback failure returns failure and
   releases the partially created context.
3. Establish vector/lock, object and function ownership using the measured
   kernel ABI. Use a per-instance vtable frontend or an original subclass;
   the implementation must prove superclass/teardown compatibility before a
   guest candidate is approved. Do not call inherited Samsung vector/GPIO
   methods. Their status/shadow format is not an A64 format.
4. Publish the original parent-identification property and named controller
   only after initialization succeeds. At this first gate the client map is
   empty. Legacy `newAppleARMFunction` requests return a traced non-fallback
   error with a null object; unimplemented interrupt-registration requests
   return unsupported with outputs left empty;
   registration lookup itself remains valid. Unregister/disable/stop paths
   must be safe for that unregistered state.
5. Record bounded diagnostics: requested property name, operation tag, vector,
   mode, caller, result and owner. Log actual calls rather than manufacturing
   successful callbacks. Preserve timer progress and allow real later driver
   failures to remain visible.

Publishing a partial provider is meaningful only if its error paths are
implemented too. Rejecting a pin operation differs from returning a made-up
low value; an unsupported register or source must never be converted into an
idle/no-interrupt success. The
stock consumer may then fail to start or remain required by another service.
That is the next fact to localize, not something to suppress.

Stock GPIO's object-vptr free slot `0x034` delegates to `IOService::free`, and
stop slot `0x164` delegates to `IOService::stop`. Its destructors call the base
`IOInterruptController` destructor; the deleting destructor then deletes the
128-byte object. Thus native context/PIO ownership needs explicit cleanup
frontends; inherited methods do not establish native resource cleanup. An
inherited free/delete chain must not retain a pointer to a freed frontend
table. A static module-lifetime table with per-instance contexts is a smaller
initial choice than heap-allocating tables during start. Before implementation
approval, finish the exact cleanup sequencing and base vector allocation
contract. No base vector method may see uninitialized stock fields.

The original [named GIC provider](../../platform/native/pinephone-xnu-gic/provider.c)
already demonstrates the reusable design pattern: injected kernel operations,
checked provider/name identity, named dictionary publication, explicit source
admission, base-vector callbacks and owner teardown. It supports 4A102 MMC2
GIC ID94 only. Its 4A object/table layout and hardwired source must not be used
as 10B500 GPIO bindings. Reuse its policy and independently measured vector
stride/action ownership, not its slot constants or MMC2-specific GIC setup.

## Reusing polling, then adding one signal

The accepted button backend owns PMIC PEK/LRADC polling and stock HID
dispatch. Its shared hardware code is a valid basis for a future exact-build
10B500 AppleM68Buttons wrapper; its old object offsets and call sites are not
10B500 bindings. Such a wrapper can replace the five legacy GPIO button
queries with real button samples. It does not require GPIO EINT or a pretend
Samsung PMU. The first observed button demand makes this a better first
client investigation than translating unrelated radio pins.

PH4/PH11 polling and reset handling also carry over for Goodix. Before mapping
the archived N1/N88 touch source (vector `0xb4`) to PH4, provide the real native
Goodix backend and trace N1's event-source contract. A source number alone
does not prove transport or ownership. For the first IRQ-like delivery gate,
poll a real modeled pad through a stock kernel thread call and dispatch only
an explicitly admitted callback; label it polling, including cadence and
missed-edge limits. Nothing else may acquire that pin.

This route avoids an EINT model initially. It does not support pulses shorter
than the polling interval and must not claim hardware IRQ timing. Unmapped
baseband, Apple PMU/LCD and other GPIO source numbers continue to fail
explicitly. If a consumer requires their semantics for BSD, implement its
actual native service contract separately.

## Existing QEMU capability and the optional hardware IRQ extension

Current `vendor/qemu-ios/hw/arm/virt.c` source SHA-256 is
`9b4073f73fbc8f1ae0d6518d09d43d61af981a92c089b05f10529cf7ed1f9c4e`.
This is source inspection, not a new build or execution receipt.

| Capability | Current model |
| --- | --- |
| PH4 external pad | `ph4-input-high` property; setter changes the modeled pad level and performs no IRQ action |
| PH4 read | Pad level is reflected in PH_DATA only when its mux is input (`0`) |
| PH11 reset latch/mux | Checked output transactions supported by the shared backend |
| PH4 mux `6` / EINT registers | Unsupported; the current write path admits PH4 mux `0` or `7` only |
| EINT pending/mask/ack and GIC parent | Absent |
| Other unmodeled PIO words | `MEMTX_ERROR`, preserved |

An externally controlled pad level is a synthetic model stimulus, not proof
that a Goodix device or a physical phone supplied it. The old inspection-only
PIO watch module observes register changes; it supplies no interrupt route.

A real hardware-IRQ candidate would extend the external model for **PH4 only**:
IRQ mux, its documented trigger configuration, pending latch, mask and
write-one-to-clear acknowledgement, plus the verified PH-bank parent route.
Keep all unrelated pins/registers unsupported. The A64 SoC tree establishes
the PIO window and its three parent IRQ entries, while the common pinctrl
definitions establish trigger/register groups. The PH-specific bank mapping
and parent must be independently pinned before implementation; do not guess
from the Samsung vector or from PPI 30.
[Linux A64 SoC description](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi),
[Linux pinctrl register definitions](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/pinctrl/sunxi/pinctrl-sunxi.h)

Only after that review should an original external patch and a new pinned
QEMU receipt be proposed. It must drive a real GIC signal from the modeled
pad/trigger state, never an unsolicited guest callback or successful Samsung
MMIO access. No such external patch is part of this plan's first candidate.

## Bounded acceptance and stop conditions

Before execution: meaningful synthetic tests for exact-build/object guards,
partial-start cleanup, vector bounds, unsupported records, output-pointer
preservation, duplicate registration, teardown ordering and unrelated PIO
bits. Verify the adapter's ELF closure and slot/interworking bindings. No
large trace or external model change is needed for these checks.

One approved publication run should retain the current guest/tree hashes
except the reviewed original GPIO adapter, capture short UART and bounded
request diagnostics, and record: verified native PIO transfers, successful
named registration, actual client demands/results, timer/thread progress and
the next genuine stock wait/fault. It must report any unsupported consumer
as unsupported. No banner, BSD, IRQ delivery or input acceptance is inferred
from this registration milestone.

Later polling acceptance needs a deliberate modeled pad change reaching the
admitted stock callback once, correct disable/unregister behavior and no
callback after teardown. Hardware EINT acceptance adds edge/level, mask,
pending/ack and parent GIC tests after the external extension. Normal banner,
BSD/readonly root and launchd remain separate gates. Stop at a new unsupported
hardware fault; after three unsuccessful attempts at one blocker, retain the
evidence and move to another independent task.

Private evidence is under ignored
`work/ios6-qemu-20261007-001/gpio-plan-001/`, including the original
ARMPlatform slice SHA-256
`31de63b94a1e445bacb7312a1da99a3780199254559e78220f18a89bc3171370`,
function-symbol/stub-resolution receipts and the retained trace SHA-256
`f0e9dd048c11fa42f88ef33404e5a4760cf2c8633e7d8d5a8e95bf4294386763`.
No original firmware or instruction bytes belong in committed source.
