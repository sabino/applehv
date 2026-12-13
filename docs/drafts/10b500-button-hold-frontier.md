# 10B500 Buttons frontier: real signals and interrupt ownership

Date: 2026-10-07. AHV-058. This is static inspection of the original
iPhone2,1 / 10B500 kernel and archived tree, the pinned QEMU model source,
and the retained [partial PMGR run](10b500-pmgr-publication-progress.md).
No new guest execution, source implementation, firmware/tree change, phone,
PMIC operation or storage/network backend was used.

The next failure is an exact **five-button function and interrupt contract**.
Admitting only `function-button_hold` would expose the next missing function
or interrupt registration. QEMU's real modeled Goodix PH4 input cannot supply
the Power button. Its separate virtual P/H input bridge can supply those two
virtual signals, but has neither five independent signals nor an interrupt
route. Keep the current honest rejection until a scoped backend supplies the
contract it advertises; do not invent released samples for missing inputs.

## Evidence boundary

The retained run terminates at the actual stock panic
`AppleM68Buttons::handleStart failed to instantiate function-button_hold`,
caller `0x80988673`. Genuine timer/scheduler progress and GPIO/partial PMGR
publication precede it. The normal Darwin banner, complete platform startup,
reset, BSD/root mount and launchd remain unaccepted. The Darwin version in
panic metadata is classified separately.

| Original input / inspected module | Bytes | SHA-256 |
| --- | ---: | --- |
| Decoded original kernel | 11,821,056 | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` |
| Archived original tree | 57,856 | `6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad` |
| Original Buttons prelinked module at `0x80987000` | 16,384 | `8290fd3743d08f1d1ad55033008c81a0d04413fdba8cf58d13add4b83357e707` |
| Original CameraInterface prelinked module at `0x80b0c000` | 69,632 | `d4510162bd2df06dd47b3d2e92469105a16fd88ab7f2ef3e2c13ae8e043de20f` |

Ignored `work/ios6-qemu-20261007-001/button-hold-static-001/receipt.json`
contains 11 input hashes, 26 bounded original-kernel range hashes, exact
numeric tree records and typed ABI observations. No extracted Apple code is
included in this document or committed. Stripped methods below are behavioral
labels; exported IOKit methods retain their actual symbol names. All object
vtable offsets use the installed address point, excluding C++ metadata.

## Exact function record and creation

The original root `buttons` node matches `AppleM68Buttons`, bundle
`com.apple.driver.AppleM68Buttons`, provider `IOPlatformDevice`, with
`OSBundleRequired = Root`. Its names are, in order,
`hold`, `menu`, `volup`, `voldown`, `ringerab`.

`function-button_hold` is exactly 16 bytes. As consistently decoded
little-endian words, it contains parent `0x0e000000`, GPIO operation tag
`0x4750494f`, descriptor **`0x1607`**, argument `0x100`. The parent's raw
bytes are `00 00 00 0e`; this representation must match the existing function
registry, not a newly invented handle.

The descriptor bytes are `07 16 00 00`, not word `0x716`. Stock GPIO-function
init at `0x807889c8` interprets the descriptor as port in bits `31:8` and pin
in bits `2:0`, rejects nonzero bits `7:3`, and requires port below the
provider's 46-port count. It converts to `(descriptor >> 5) | (descriptor & 7)`.
Thus hold is port 22, pin 7, linear index **`0xb7`**, matching its archived
interrupt vector. Literal `0x716` fails that pin-encoding guard and must not
be used as an equivalent value.

| Name | Descriptor | Linear index / IRQ vector | Argument | IRQ flags |
| --- | --- | --- | --- | --- |
| hold | `0x1607` | `0xb7` | `0x100` | `7` |
| menu | `0x1606` | `0xb6` | `0x100` | `7` |
| volup | `0x1600` | `0xb0` | `0` | `5` |
| voldown | `0x1601` | `0xb1` | `0` | `5` |
| ringerab | `0x1403` | `0xa3` | `0` | `7` |

The shared lookup is `0x804ac770` for a C-string name and `0x804ac79c`
for its OSSymbol. It validates OSData length at least eight, waits for the
function-parent service and invokes `newAppleARMFunction` through provider
slot `0x1e0`. Arguments are provider / exact creation symbol / wait flag /
requesting node in `r0..r3`; stack words are name symbol, raw OSData and
output-object pointer. The output starts null. Creation status
`0xe00002c7` requests generic fallback allocation; the current GPIO adapter
correctly returns non-fallback `0xe00002bc` and null for absent signals.

The stock GPIO factory at `0x807882c0` recognizes that exact symbol, requires
GPIO tag at raw `+4` and length at least 16, then allocates a 44-byte object.
Lookup initializes the produced object through slot `0x38`, releases it on
failure, and returns its owned reference on success. No successful function
is produced by this research step.

## GPIO function execution and lifetime

The original function has vptr `0x8078db38`; init is Thumb `0x807889c9`
at slot `0x38`, execute is Thumb `0x80788911` at slot `0x3c`, and free is
the inherited `0x804ac945` at slot `0x34`. Init calls base initialization
`0x804ac8e8`, retaining provider, raw OSData, requesting node and name exactly
once at offsets `0x08/0x0c/0x10/0x14`. Base free releases and clears those
four references. GPIO init casts the retained provider to the original GPIO
metaclass and stores a borrowed alias at `+0x18`; retaining a copied vtable
alone does not satisfy the real class cast.

Init copies the raw four words to `+0x1c..+0x28`, validates/converts the pin,
then **executes the initial operation before returning true**. Returning an
allocated stock function without supporting this operation would expose the
same unsupported Samsung hardware demand during init.

Execute takes `this` in `r0`, optional input-word pointer in `r1`, optional
output-word pointer in `r2`, and optional operation-word pointer in `r3`.
It returns a 32-bit IOReturn. The argument word's four bytes become mode,
XOR-polarity byte, initial value and post-mode at `+0x28..+0x2b`:

| Request | Actual stock behavior |
| --- | --- |
| Operation pointer, word `0/1/2/3` | Dispatch provider slot `0x378` with mode `0`, `1`, argument byte 0, or argument byte 3, respectively |
| Operation word above `3` | Return `0xe00002c2` |
| Input pointer, no operation pointer | Write `*input ^ argument_byte_1 ^ 1` through provider slot `0x37c` |
| Output pointer, no operation pointer | Read provider slot `0x380`, store `raw ^ argument_byte_1 ^ 1` |
| No pointers | Mode byte `1` writes transformed initial value; otherwise dispatch configured mode through slot `0x378` |

Hold's argument is bytes `00 01 00 00`: mode zero, XOR byte one, initial
zero, post-mode zero. Its read transform therefore preserves the provider's
raw bit. Menu is the same; the other three functions invert the raw bit.
These are stock signal transforms, not evidence of the PinePhone's wiring.
Stock Buttons additionally inverts `ringerab` before comparing HID state.

Provider read `0x80788790` first calls mode dispatcher with mode zero, then
reads Samsung word `linear_index * 4` and masks bit zero. Provider write
selects mode `0xe/0xf`. The mode dispatcher modifies its configuration shadow
and writes Samsung GPIO; these numeric modes are not A64 mux encodings.
Stock execute returns success after those dispatches, and raw-read returns
only a bit without an error channel. More critically, the Buttons state-read
caller ignores execute's IOReturn and consumes its output. A new implementation
cannot return an error with an unwritten output and hope that this consumer
handles it. Admit an owned source before creation; reject an unowned creation
or fail explicitly before emitting an unsupported sample.

The retained function keeps its provider alive. Teardown must quiesce IRQs,
timer/workloop callbacks and escaped function calls before freeing native
storage. Original Buttons free at `0x80988a30` releases its read functions,
IRQ event sources and workloop. That inspection alone does not prove full
timer/wake-function/name cleanup or safe ordinary unload; do not advertise it.

## What stock Buttons actually requires

Buttons is a 300-byte object, vptr `0x80989198`. Its `handleStart` is Thumb
`0x80988551` at slot `0x338`. It reads the name list, calls the inherited
handle-start contract, creates its workloop and timer event source, then loops
over **all five** names. Required read functions live at `+0x7c`, optional wake
functions at `+0xa4`, IRQ event sources at `+0xcc`, timer at `+0xf4`, HID state
mask at `+0xf8`, count at `+0xfc`, name symbols at `+0x100`.

For each name, it looks up `function-button_<name>` and panics if null at
`0x8098866e`. It looks up `function-wake_button_<name>` without a null-failure
branch, then calls exported `IOInterruptEventSource::interruptEventSource`
at `0x80258b34` with owner Buttons, its IRQ callback, provider buttons nub and
source index. A null event source causes another stock panic at `0x809886b6`.
It adds every source to its workloop and enables all sources and the timer.
The two archived wake records belong to another provider and are optional
here; inventing wake counters is unnecessary.

IRQ creation genuinely queries the controller type and registers a handler.
Exact binary `IOInterruptEventSource::init` at `0x80258a50` requires successful
`getInterruptType` and `registerInterrupt`; free at `0x80258b98` unregisters.
The GPIO type method `0x80788438` derives type from flags bit zero, overriding
it to **zero when bit two is set**. Consequently all five sources return type
zero. Actual event-source init treats **type one** as auto-disable and uses
the normal interrupt callback for type zero. Do not assume these are the
auto-disabled path. Enable/disable, registered callback owner, source index,
workloop scheduling and unregister must all be backed by real state.
The public service model describes the same lifecycle, but is supporting
source rather than the exact mobile binary.
[Apple XNU IOInterruptEventSource.cpp](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-2050.48.11/iokit/Kernel/IOInterruptEventSource.cpp)

Buttons IRQ callback Thumb `0x80988c89` schedules its timer using
`setTimeoutUS(14000)`; timer callback `0x80988c99` invokes state-read slot
`0x3ac`, Thumb `0x80988a99`. That method calls each of the five read functions
with a four-byte output pointer, normalizes nonzero to one, then dispatches
the state-update slot `0x3b0`, Thumb `0x80988ae9`. State update suppresses
unchanged values and sends stock HID keyboard events: hold uses page `0x0c`,
usage `0x30`; menu uses page `0x0c`, usage `0x40`. This is a 14 ms delayed
read after an interrupt, not a continuously recurring button poller.
The timer's installed vtable slot `0x78` resolves to exported
`IOTimerEventSource::setTimeoutUS` at `0x8025a8ec`.
[Apple XNU IOTimerEventSource.cpp](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-2050.48.11/iokit/Kernel/IOTimerEventSource.cpp)

Opening the service initializes state by calling the same full read loop.
Power-state zero disables all IRQ event sources and cancels the timer;
power-state nonzero optionally consumes wake counters, enables the sources
and schedules that delayed read. A startup-only function object is therefore
insufficient for later open, power and interrupt paths.

## QEMU virtual input is separate from physical Power

Inspected `vendor/qemu-ios/hw/arm/virt.c` has SHA-256
`9b4073f73fbc8f1ae0d6518d09d43d61af981a92c089b05f10529cf7ed1f9c4e`.
The existing executable has SHA-256
`fc5b34c3af2f48b774d5b683f0544dfad9469b58ec4b7b76972767a52f28c01c`,
matching the retained run's pinned binary. This study did not rebuild or
execute it and does not substitute a source inspection for a dynamic test.

Modeled PH4 reads the external `ph4-input-high` state only while its mux is
input. PH4 is the Goodix signal; PH11 is its reset output. PH4 EINT mux and
PIO pending/mask/acknowledgement registers are unsupported, with no EINT-to-GIC
delivery. Renaming this signal to Power would read an unrelated input.

The separate diagnostic bridge is at `0x0b000000`: offset zero is a
three-bit mask, offset four a change counter. Host P press/release changes bit
zero, H changes bit one; QOM `button-mask` explicitly changes modeled state.
The third mask bit has no P/H key assignment, and its role must not be inferred
as the remaining three stock buttons. The bridge is outside the A64 peripheral
map, read-only to the guest, and has no IRQ delivery or connection to RSB,
LRADC or PH4. It is an honest **virtual** source when identified as such.
[Existing QEMU bridge scope](../27-pinephone-qemu-platform.md)

Physical PinePhone Power instead comes from AXP803 PEK status `0x4c` through
the existing native RSB path, with observed bits acknowledged before dispatch.
Physical Volume uses LRADC. That distinction is also present in the
[native button backend](../../platform/native/pinephone-xnu-input/native_buttons.c).
The inspected QEMU AXP803 model does not implement PEK `0x4c`; unsupported
reads fail/NACK. Its LRADC data is always zero with no bridge connection.
Neither demonstrates a Power/Volume stimulus. No physical mapping, PMIC
change, or manufactured released sample is proposed here.

Keeping the unmodified five-button frontend would require five explicitly
modeled virtual signals and a real registration/enable/disable/event/unregister
backend. Existing P/H and one extra mask bit cannot prove that. Another
possible original frontend could explicitly expose only the two modeled P/H
inputs and retain stock HID dispatch, as the legacy adapters do. Its metadata,
publication, lifetime and executable footprint would need separate review;
it would not be acceptance of the stock five-input GPIO contract.

## ISP reset and camera clock: warnings at these branches

Original ISP `function-sensor_extclk` and `function-sensor_shutdown` are
16-byte GPIO records, descriptors `0x0307/0x0306` (linear `31/30`), argument
`0x02000101`. Their initial byte mode is one, XOR byte one, initial value zero,
post-mode two. Their Samsung alternate-function demand cannot be mapped to an
arbitrary A64 pin or reported as an enabled A64 camera clock.

ISP `function-device_reset` is a 12-byte PMGR record, parent `0x0f000000`,
tag `0x41525354`, argument `0x12`. Camera uses typed reset-function lookup
Thumb `0x804aca4d`, which rejects/releases a generic function that fails its
metaclass cast. A fake generic function cannot satisfy that demand.

Camera start Thumb `0x80b0c999` saves those functions at `+0x11c/+0x120/+0x124`.
At `0x80b0cb76`, a null external-clock function branches to the warning at
`0x80b0cb86`, then **continues at `0x80b0cb8e`**. A present function receives
operation-pointer word three through execute. Missing shutdown skips its
write at `0x80b0cb9e` and continues at `0x80b0cbae`. Neither branch itself
returns false or panics. Later ISP IRQ recovery at `0x80b0dc94` skips the
typed reset slot `0x40` when null, prints at `0x80b0dca0`, and continues
recovery at `0x80b0dca8`; it does not manufacture successful reset.

These null-function branches are optional warnings **at those sites**. Camera
still has mandatory allocations, memory maps, ISP/ispcpu event sources,
workloop additions and further dependencies that can fail its start. Their
success, complete camera startup and working sensor clock/reset are not
accepted. The retained UART proceeds to other stock services and then the
Buttons panic, so treating its external-clock warning as the terminal failure
would mislocalize this run. No Camera driver, provider or tree was pruned.

## First evidence gate

Before another guest run, select and close one honest virtual-input contract:
either the stock five-function/five-IRQ frontend with real modeled sources,
or a separately guarded original two-input Buttons frontend tied solely to
the existing P/H bridge. For either, prove press and release come from actual
modeled state, unknown inputs fail explicitly, state is read at the stock
14 ms boundary, function/event owner references remain valid, and callbacks
cease after disable/unregister/teardown. Synthetic fixtures should test ABI
and lifecycle; they cannot establish a guest or physical event.

Only after that closure, one bounded diskless QEMU trial could establish
genuine stock Buttons publication/open and a host P/H stimulus reaching the
stock HID consumer without Samsung MMIO or invented button values. Record
the next exact IOKit dependency rather than promise the Darwin banner. The
mandatory ARMIO clock-gate demand, unobserved CPUIdle setup, clean reset,
normal banner and launchd remain separate unaccepted gates. This read-only
study makes no additional execution or implementation authorization.
