# 10B500 CPUIdle, clock queries and ownership

Date: 2026-10-07. AHV-058, static follow-up to
[the performance-controller fault](10b500-performance-frontier.md).
Original iPhone2,1 / 10B500 firmware was inspected; no new guest run, source
hook, tree change, phone access, storage operation or CPU-clock write occurred.

A minimal original provider can truthfully publish the **admitted boot-CPU
notification and deadline-policy contract**. Stock XNU already executes WFI;
the new provider must not sleep a second time. Current clock queries are a
separate AppleARMIO interface, so performance-provider publication alone does
not establish truthful clock reporting. A guarded query frontend and explicit
hardware/name admissions are also needed. This is design feasibility, not
compiled-size or runtime acceptance.

## Function creation and object ABI: firmware-confirmed

`AppleARMCPU::start` obtains `function-cpu_idle` at `0x804ac1c8`, stores the
returned function at CPU-object offset `0x6c`, and calls its slot `0x3c`.
The archived CPU0 record is eight bytes: parent word `0x0f000000`, operation
word `0x63707549`. Its original input hash and tree-property hashes are in
the numeric receipt below; these are not invented platform records.

The lookup at `0x804ac79c` validates OSData length at least eight, waits for
the matching function-parent service, then calls its `callPlatformFunction`
slot `0x1e0`. The creation ABI is:

| Location | Argument |
| --- | --- |
| `r0` | Function-parent service |
| `r1` | Exact `newAppleARMFunction` symbol from global `0x804d205c` |
| `r2` | Wait flag, zero in this caller |
| `r3` | Requesting node |
| Stack `+0/+4/+8` | Function-name OSSymbol, raw function OSData, output-object pointer |

The output starts null. **Creation status `0xe00002c7` causes generic
AppleARMFunction allocation**, rather than an absent operation. An original
provider must reject unowned functions with a non-fallback error and null
output. Other creation failures with null output return no function. The
lookup calls slot `0x38` to initialize a produced object, releases it on
initialization failure, and returns the successful object with its ownership
reference. A new implementation must guard exact build, requesting node,
OSData size/tag, service identity and admitted CPU before allocation.

The performance factory at `0x804b123c` selects the CPU-idle tag and allocates
28 bytes at `0x804b1338`. The exact class is
`AppleARMPerformanceControllerFunctionCPUIdle`, metaclass object
`0x804d2230`, object vptr `0x804cd3d8`:

| Slot / field | Contract |
| --- | --- |
| Slot `0x38`, Thumb `0x804b5549` | `bool init(this, provider, raw OSData, requesting node, name on stack)` |
| Slot `0x3c`, Thumb `0x804b5501` | `IOReturn execute(this, packed command, output pointer, unused argument)` |
| Fields `0x08/0x0c/0x10/0x14` | Provider / OSData / requesting node / name, each retained once |
| Field `0x18` | Borrowed performance-provider alias, no additional retain |
| Slots `0x10/0x14` | Retain / release |
| Slot `0x34`, Thumb `0x804ac945` | Releases and clears the four retained fields |

Base initialization at `0x804ac8e8` performs those four retains. Subclass
initialization casts the provider against the **metaclass object**
`0x804d21e8`, then stores the alias; success alone does not guarantee that
alias is non-null. Reusing the stock function class therefore requires a
provider whose actual class identity satisfies the original cast. A copied
vtable without that identity is insufficient. A separate original function
class would instead need its own explicitly verified lifetime/virtual ABI.

## CPU operations and the actual WFI site

Slot `0x3c` returns a 32-bit IOReturn in `r0`. It extracts core index from
command bits `31:24`, operation from `7:0`; the stock routine ignores bits
`23:8`. The measured dispatch is:

| Operation | Provider slot | Output / purpose |
| --- | --- | --- |
| `0x10` | `0x374` | Processor-info setup buffer |
| `1` | `0x3e0` | Entry notification and a `uint64_t` auxiliary interval |
| `0` | `0x3e0` | Exit notification and a `uint64_t` auxiliary interval |
| `2` | `0x3e8` | Query of an auxiliary deadline-policy interval |

Unknown operations return `0xe00002c7` from execute; this execute return is
distinct from the creation fallback. A native implementation should also
reject nonzero reserved command bits and unadmitted cores explicitly.

**CPU start ignores operation `0x10`'s return status.** Once a function is
nonnull it installs notification/query wrappers at `0x804ac48c` and
`0x804ac4bc`, regardless of that status. Reject an unsupported CPU during
creation; returning an operation-`0x10` error later does not stop registration.
An admitted function must produce valid setup every time.

The exact stock sequence is already architectural:

1. Kernel ARM code calls the entry notification at `0x8007cc5c` with event
   `1` and a zero-initialized, eight-byte output.
2. At `0x8007ccbc` it calls stock wait helper `0x80088bc4`; that helper
   executes `DSB` at `0x80088be8`, then **WFI at `0x80088bec`**.
3. Exit code calls the notification at `0x8007cd28` with event `0` and
   another zero-initialized, eight-byte output.
4. Separate policy-query code calls the registered query callback at
   `0x8007cdb0`; this path itself contains no WFI.

The caller interprets a nonzero interval as an additional deadline, using
`clock_absolutetime_interval_to_deadline`, then updates the stock clock. Zero
clears that additional deadline. It does **not** disable ordinary kernel
timers. A truthful fixed policy can track notification entry/exit and return
zero additional policy intervals without claiming DVFS, deep sleep or a
Samsung power transition. It must preserve the ordinary stock WFI/timer path.
This refines the earlier draft's suggested provider-side WFI gate: observe
the **existing stock WFI**, rather than adding WFI to a callback.

## Processor-info setup and lifetime

Provider setup `0x804b3e20` supplies a stable destination pointer at info
offset `0x1c`. `ml_processor_register` at `0x800885f8` writes kernel callback
`0x8007cd6c` through that pointer. Stock provider field `0x58` is thus a
**callback pointer**, not a timer counter. CPU start subsequently replaces
info `0x18/0x20/0x24` with the CPU notification wrapper, CPU query wrapper
and CPU-object refcon. Kernel registration stores those at CPU-data
`0x98/0xd4/0xd8`.

Info offset `0x30` is converted by exported
`nanoseconds_to_absolutetime` at `0x8008b8d8`. The Samsung initializer
`0x80789e00` supplies `30000` there, with zero `0x28/0x2c`. That is stock
Samsung policy data, **not a measured A64 WFI latency**. A proposed fixed
provider may use the original zero/default setup semantics for no additional
PMGR power-state latency, but must document that choice and test its scheduler
effect; it must not copy 30000 and call it an A64 measurement. The original
absent-function branch leaves the pre-zeroed setup buffer in place.

The CPU keeps the owned function in field `0x6c`; its wrappers dereference
that field on every notification/query. The function retains its provider and
requesting node. Ordinary provider unload, processor unregister and release
of this boot-lifetime cycle are **not proven**. A prototype must keep context,
virtual tables and callback destinations valid until VM destruction. Partial
initialization may unwind before publication/processor registration; releasing
the provider after registration while callbacks remain would be invalid.
Do not label shutdown or unload safe from balanced object-init/free alone.

## Clock query ABI: a different frontend

The clock path is `AppleARMIODevice` → its AppleARMIO parent, including the
stock `AppleS5L8920XIO` subclass. It does not call a PMGR function to fetch
rates. AppleARMIODevice vptr is `0x804cba78`, parent field `0x50`, clock-ID
count/array `0x54/0x58`. Its exact query slots are:

| Device slot / Thumb function | Input | Parent slot | Return |
| --- | --- | --- | --- |
| `0x33c` / `0x804af191` | Index into nub's clock IDs | `0x338` | Borrowed OSSymbol or null |
| `0x340` / `0x804af1b1` | Index into nub's clock IDs | `0x33c` | 64-bit rate |
| `0x344` / `0x804af1d5` | C-string name | `0x340` | 64-bit rate |
| `0x348` / `0x804af1f5` | OSSymbol name | `0x344` | 64-bit rate |

Named queries pass the nub's ID array/count in `r2/r3`. Rates return `r0`
low and `r1` high, **without an IOReturn**. Bounds failure, null name or
not-found returns both words zero. The C-string wrapper at `0x804aef88`
creates an owned temporary OSSymbol, dispatches the symbol query, releases
the temporary, and preserves both result words. Symbol results from the
name-by-ID method are borrowed; a caller retaining one must own its retain.

Base AppleARMIO vptr `0x804cb6a8` answers from arrays at fields `0x60/0x64`,
with count `0x5c`. Base symbol lookup scans those names; it does not use the
passed subset array. S5L IO vptr `0x8078d1b8` overrides ID/name queries at
`0x80787cec/0x80787d24/0x80787d60`. For IDs `0x100..0x11b`, it scans
28 cached, 40-byte records, with a 64-bit rate and four name aliases;
symbol lookup respects the supplied extended IDs before its base fallback.

`AppleS5L8920XIO::start` at `0x80787a14` zero-extends original
`arm-io/clock-frequencies` words into those rates. **All 128 original property
bytes are zero.** Six base named rates are separately cached:

| Name | Original source |
| --- | --- |
| `fclk` | `gPEClockFrequencyInfo +0x48/+0x4c` |
| `aclk` | `+0x78/+0x7c` |
| `hclk` | `+0x30/+0x34` |
| `pclk` | `+0x60/+0x64` |
| `nclk` | `+0x90/+0x94` |
| `usbphyclk` | Separate original property, 32-bit rate zero-extended |

`gPEClockFrequencyInfo` is exported at `0x8033fa54` in runtime BSS.
These offsets establish source flow, not a new A64 interpretation of every
Samsung name. Original CPU frequency properties are zero too. The earlier
timer adapter supplies measured 24 MHz **timebase/fixed-frequency**; that
does not authorize equating all CPU or device clocks to CNTFRQ.

A native query frontend must map each admitted old name/ID to an actual
owned A64 clock and return its verified current rate. It must return the
stock zero/not-found sentinel for unowned queries and record the rejected
demand. Every newly reached caller must be checked for zero-rate handling
before broader execution; no general proof that all stock clients tolerate
unknown rates exists. Do not populate the cached Samsung tables with guessed
rates to make initialization appear successful.

## Genuine read-only CCU scope and candidate prerequisites

Pinned QEMU source models CCU `0x01c20000` reads at `+0x00` CPU PLL,
`+0x50` CPUX/AXI selection, and `+0x54/+0x58` bus selection/dividers.
The CPUX mux selects a defined oscillator or PLL source; AXI is separately
divided. Resolve a selected PLL through its verified parent/factors; report
unknown if a source, oscillator frequency or enabled state lacks evidence.
Do not infer CPU rate from the timer. Preserve PLL/mux/dividers and voltage
bit for bit. A raw current-state query can report decoded source identity
even when rate is unknown.
[Linux v6.12 A64 CCU driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)

Current QEMU reset values of the two CPUX words are source-derived zero,
**not a captured live snapshot**. Unsupported model reads log a guest error
and return zero; only source-admitted offsets may be decoded. A decoded model
clock describes that modeled register configuration, not TCG instruction
rate or physical PinePhone frequency. No PLL/mux/divider write or PMIC access
is needed for this query/notification gate.

There is a capacity constraint: the current GPIO code occupies 1900 of its
1916-byte executable slot. The shared 64 KiB data reserve is execute-never
after VM initialization. The new provider cannot fit by adding code to that
GPIO slot or changing the data reserve's permission. It needs a separately
measured, guarded performance/query executable footprint, with private
context/vtables in nonoverlapping space inside the existing data reserve.
The stock performance start footprint alone is 700 bytes; no compiled
provider-size claim has been made. Every remaining inherited virtual must be
classified, overridden or safely admitted before using a larger footprint,
so no Samsung register path remains reachable.

Before any candidate run, verify synthetic creation/error/null behavior,
OSObject retain/release and cast identity, op-`0x10` setup despite its ignored
status, callback lifetime, ARM/Thumb interworking, query's 64-bit return,
unknown-rate caller behavior, exact hash/slot/data bounds and forbidden-write
coverage. Keep all original demand records. Reject DVFS, deep sleep, voltage,
unmapped reset/power/gate operations before the generic creation fallback;
reject unsupported management instead of calling Samsung methods.

The first bounded runtime gate is real function-parent publication, an actual
stock CPU-idle request, the existing WFI instruction waking through the
already working stock timer/GIC, and admitted query output matching a live
read-only CCU snapshot. Confirm PLL/mux state unchanged and capture the next
real wait/fault. Publication alone proves neither this gate nor normal banner,
BSD/root, launchd or restart. This read-only study authorizes no implementation
or new run.

## Evidence receipt

Ignored numeric-only receipt:
`work/ios6-qemu-20261007-001/cpu-idle-clock-abi-static-001/abi-receipt.json`,
SHA-256 `310e541c8418c031b6d5104f0e21d1aa3146e95a789aeddc9bb892cc399ad49d`.
It records 21 original code/data-range hashes, numeric virtual slots, tree
property hashes, exact ABI distinctions, capacity and remaining gates; no
new Apple code bytes or disassembly were saved. Original kernel SHA-256 is
`ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78`, tree
`6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad`.
The retained GPIO-004 evidence establishes prior timer/scheduler progress and
the next performance MMIO abort, not execution of the newly studied idle
callbacks. No code tests were run for this documentation-only study. Original
input/range hashes, receipt JSON and local document links were checked; more
than 100 GB remains free. Static firmware, model-source facts, proposed policy
and unverified runtime claims remain separate above.
