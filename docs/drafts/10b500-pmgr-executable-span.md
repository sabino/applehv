# 10B500 PMGR executable footprint and honest admission boundary

Date: 2026-10-07. AHV-058. Read-only follow-up to
[the CPUIdle/query ABI](10b500-cpu-idle-clock-abi.md). No implementation,
new QEMU run, tree edit, physical access or storage change occurred.

A separate **5,188-byte** original executable method span is available for
an exact-build PMGR frontend candidate. It preserves the class's original
constructors, destructors and metaclass identity and leaves the shared 64 KiB
data reserve execute-never. This resolves where to attempt a bounded original
provider, not whether compiled code fits or normal startup succeeds. The
genuine boot-CPU zero-extra-deadline policy is separable from unresolved clock
rates and mandatory peripheral-gate demands.

## Span, hashes and incoming references

The proposed replacement is original stock
`AppleS5L8920XPerformanceController` code at:

| Guard | Exact value |
| --- | --- |
| Start / exclusive end | `0x80788c64..0x8078a0a8` |
| Bytes | `5188` (`0x1444`) |
| Original kernel file offset | `7634020` |
| Original span SHA-256 | `284ae583aae51cb1b926ca6bcc3b8c3cc68a5a1b3151264df3a283b10ff9f7bc` |
| Original object vptr | `0x8078dbd8`, 1,104-byte table |
| Original whole-kernel SHA-256 | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` |

Start `0x80788c64` is the original service start, not a constructor.
The span includes all subclass hardware methods through the final MCU-write
accessor ending at `0x8078a0a8`. The next instruction there begins another
class's constructor and is excluded. PMGR constructor/destructor/metaclass
allocation code at `0x80788ae4..0x80788c64` remains unchanged; so do the
module's initializer/terminator arrays, other classes, import stubs and data.

Scanning every aligned word in the original file-backed kernel segments
found **20 pointers into the span**, all entries in this PMGR vtable. Their
slots are:

`0x160`, `0x1e0`, `0x3b0`, `0x3b8`, `0x3bc`, `0x3d0`, `0x3d4`,
`0x3d8`, `0x3dc`, `0x3e4`, `0x3ec`, `0x3f4`, `0x430`, `0x434`,
`0x438`, `0x43c`, `0x440`, `0x444`, `0x448`, `0x44c`.

Focused disassembly found no direct incoming branch from outside the span
in its owning module. Conservative branch-encoding scans across the kernel's
file-backed `__TEXT`, `__KLD` and `__PRELINK_TEXT` also checked possible
foreign calls. One Thumb encoding candidate at `0x80b00018` was the second
halfword of a non-branch instruction beginning at `0x80b00016`; 16 ARM
encoding candidates had local Thumb non-branch contexts. These are static
checks, **not a complete indirect-call graph or proof of future reachability**.
Any future stager needs exact span/vtable guards and unrelated-byte checks;
it must never leave an original vtable entry pointing into repurposed code
after the native table is installed.

## Preserve identity and generic lifecycle; own performance policy

Stock allocation remains `0x620` bytes. Its original constructor chains
through `AppleARMPerformanceController` constructor `0x804b08fc`, retaining
the class hierarchy needed by the CPUIdle function's exact cast. Original
destructors chain through `0x804b0940` to exported `IOServiceD2` at
Thumb `0x80245401`; the inspected immediate chain has no Samsung MMIO.
This supports preserving constructor/destructor identity, not unloading a
provider with registered CPU callbacks.

Generic IOService start/stop/free entries are Thumb
`0x802463e1/0x802463e5/0x802463e9`. The original subclass start instead
calls full performance-policy start `0x804b0994`, which initializes the
Samsung performance/DVC state described in the earlier study. A fixed
frontend must use the measured generic service lifecycle and original
class identity, while owning its publication, context and policy. It must
not call the full inherited performance start and pretend its hardware
state was initialized.

There are **70 performance-specific virtual slots** at `0x338..0x44c`,
including inherited methods outside the candidate span. Merely replacing
the 20 overwritten subclass targets leaves inherited policy operating on
uninitialized Samsung state. A prototype must classify these slots and
replace every unadmitted extension with an explicit terminating demand
report; use an error only where the actual return ABI supports it. Raw
register reads have no error channel, so returning a fabricated zero is
invalid. Generic class/IOService virtuals remain original where their
contract is known to be independent of performance hardware.

The admitted CPU-only path needs original behavior at native equivalents
of provider slots `0x374`, `0x3e0` and `0x3e8`, plus guarded function
creation at `0x1e0`. Reusing the original CPUIdle function object retains
its original init/free and avoids adding a second function-class footprint,
provided the native provider passes the actual metaclass cast. Its
operation-`0x10` setup must always succeed for the admitted CPU; stock ignores
that operation's error result. Unsupported creation must use a non-fallback
error and null output. Notification/query success means no extra policy
deadline; no additional WFI, voltage or PLL transition is claimed.

The existing GPIO executable region remains separate. Its context ends at
`0x810007ac`; a proposed new data area starting at `0x81001000` would avoid
the currently measured console/timer/GPIO context. Private PMGR vtables,
callback destinations and state can remain within the existing
`0x81000000..0x81010000` data reserve. Actual new data/code sizes require
linker bounds and inspection; no allocation or permissions change is proposed.

## Newly closed next demand: clock gate is mandatory

Original `AppleS5L8920XIO::start` calls the function lookup for
`function-clock_gate` at `0x80787c62`. It stores the result at IO-object
offset `0x78`; if null, it calls stub `0x8078c8f4` at `0x80787c72`.
The stub resolves through original pointer `0x8078d0dc` to exported
`panic`, Thumb `0x80017c11`. The subsequent gate method `0x80787de0`
uses the function object's slot `0x3c`; it cannot safely use a null object.

Therefore a CPUIdle-only provider can publish truthfully and measure the
next dependency, but **does not satisfy full AppleARMIO start**. The native
provider must either implement an explicitly mapped, owned A64 gate contract
with genuine admission/readback/lifecycle, or allow the original panic to
record the missing demand. It must not create a successful gate function
that changes no hardware solely to get past this check. Removing the demand
or setting another readiness field to avoid it is outside this plan.

Clock **queries** remain a different contract: original IO rates are cached
from zero placeholder properties/runtime platform data. Query frontends need
their own exact entry or parent-object guards, actual clock-name/ID mappings,
source-admitted current CCU reads and rate/not-found return semantics.
Borrowed names and 64-bit results must preserve the ABI in the previous
draft. A zero-extra-deadline CPU policy neither establishes a clock rate nor
implements any peripheral gate. Those scopes must remain separate in tests
and reports.

## Before a bounded candidate run

Compile only original adapter code into the guarded 5,188-byte span; retain
the original start entry, install the private table before any repurposed
method can be called, and fill unused executable padding with deliberate
traps. Synthetic checks must cover all 20 original targets, all 70 extension
slots, exact cast/creation/setup/ownership, callback lifetime, partial-start
rollback, ARM/Thumb interworking, code/data bounds, and unchanged unrelated
bytes. No native code has yet been compiled against this capacity.

The smallest honest next run can prove real function-parent publication and
the already measured CPU-idle contract, with the existing stock WFI/timer
wake and an unchanged CPU PLL/mux. It must capture an unimplemented
clock-gate/query demand as such. Extending that gate to full AppleARMIO/BSD
requires actual owned gates and truthful rate admissions; no banner/reset or
launchd claim follows from provider publication. Do not expand physical or
storage scope from this QEMU-only plan.

The ignored numeric receipt is
`work/ios6-qemu-20261007-001/pmgr-slot-static-001/span-receipt.json`,
SHA-256 `f0bb848b88ea38fa0d5cf94c337604d2efd3d4423b3bff5b6d230b869dab5c3c`.
It records span/identity/gate hashes, the 20 incoming pointer addresses,
branch-scan limitations, lifecycle bindings and remaining checks. No new
Apple code bytes or disassembly were saved. Receipt ranges and document
links/whitespace were checked; no source tests or new guest runs occurred.
