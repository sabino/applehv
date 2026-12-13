# 10B500: performance controller is a clock/power contract

Date: 2026-10-07. AHV-058, read-only follow-up to
[the passing GPIO publication](10b500-gpio-publication-progress.md).
This study used original firmware and the retained third GPIO guest attempt.
No source hook, guest run, tree change, phone access or CPU-clock write was
made for this study.

The next fault is the first hardware snapshot in stock
`AppleS5L8920XPerformanceController::start`, not a profiling-counter read.
Replacing that read alone would leave Samsung-specific performance, voltage,
clock-gate and reset control active. A genuine fixed-clock A64 provider is
plausible, but it must replace the hardware-dependent service contract and
admit operations explicitly. It cannot report unsupported devices as ready.

## Exact reached read and initialization

Original metadata identifies bundle `com.apple.driver.AppleS5L8920X`, version
`1.0.0d1`, personality `AppleS5L8920XPerformanceController`, provider
`AppleARMIODevice`, name match `pmgr,s5l8920x`. Its active/quiesce action
priorities are `0`/`90000`. These establish matching and power-lifecycle
eligibility; they do not prove which consumers have started.

The object allocation is `0x620` bytes, with object vptr `0x8078dbd8`.
Its start slot `0x160` is Thumb `0x80788c65`; start code occupies
`0x80788c64..0x80788f20`. Start first calls the measured superclass start at
`0x804b0994`, then maps all four provider windows. Each mapping must be
non-null or start fails:

| Index | Archived child address / bytes | Translated physical address | Object mapping/base fields |
| --- | --- | --- | --- |
| 0 | `0x3f100000` / `0x2000` | `0xbf100000` | `0x538` / `0x53c` |
| 1 | `0x3fc00000` / `0x1000` | `0xbfc00000` | `0x540` / `0x544` |
| 2 | `0x40000000` / `0x4000` | `0x40000000` | `0x548` / `0x54c` |
| 3 | `0x4fffc000` / `0x4000` | `0x4fffc000` | `0x550` / `0x554` |

The physical translations follow the original `arm-io/ranges`: child
`0..0x3fffffff` maps to parent `0x80000000..0xbfffffff`, while child
`0x40000000..0x7fffffff` maps identically. The first translation is also
confirmed by QEMU's actual rejected transaction. Indices 2/3 use options
`0x100`; this study records that value without assigning it an unverified
cache-mode name.

Start calls vtable slot `0x43c` at `0x80788d66`, with offset argument `0x10`.
The measured accessor at `0x8078a088` reads from the base at object `0x53c`.
The reached instruction `0x8078a08c` then reads physical `0xbf100010`.
Retained UART records LR `0x80788d69`, PC `0x8078a08c`, DFSR `8` and DFAR
`0xc517d010`; QEMU rejects the four-byte read. GPIO publication and genuine
timer/scheduler progress had already passed. Normal startup banner remains
false; the kernel version is only in panic metadata.

Subsequent **static, not reached** start code stores hardware fields from
PC offsets `0x10`, `0x04`, `0x0c`, `0x2c`, `0x30`, `0x40`, and MCU offset
`0x10`. It scans 25 PC words at `0x10..0x70` and 51 gate words at
`0x7c..0x144`, building masks before further initialization. The raw PC/MCU
read/write slots are `0x43c/0x440` and `0x444/0x448`, respectively.
No error channel exists in those primitive register accessors.

These values later participate in real writes: stripped method
`0x80789bd0` reads and rewrites PC offsets `4`, `0x4c`, `0x10`, `0x40`,
`0x30` and `0x0c`, using the cached startup fields and requested divider.
Method `0x80789ee4` pulses a selected gate register's bit 31; method
`0x80789f2c` changes gate/divider words and PC `0x78`. Method
`0x80789e68` writes MCU offset `0x10`, delays, then reads both mapped RAM
windows. Their exact stripped method names and Samsung register names remain
unresolved. The control/data flow is enough to rule out treating the first
read as disposable instrumentation.

## Purpose and actual consumer surface

Superclass `AppleARMPerformanceController` start reads
`device-clocks-min/max` (`16`/`64`), `#performance-domains` (`1`), clock
records and timing/configuration properties. Its state initializer at
`0x804b1c7c` requires `performance-domain-features` and per-domain stock state
data. The archived feature word is `0x101`; tested bits `1` and `0x100`
select performance-state and dynamic-voltage-control paths, subject to the
superclass's enable flags. It creates provider interrupt event sources too.
Leaving this management active behind translated raw registers would not
preserve the owner's CPU-clock constraint.

The original tree contains 58 **36-byte** `device-clocks` records, 2,088
bytes total. Subclass parser `0x80789188` divides their byte length by 36
and uses byte 3 as clock ID. Labels include CPU0, UART, I2C, USB, display,
camera and storage clocks. This is not an A64 hardware-ID table.
There are 36 `clock-gates` and 33 `clock-ids` properties on stock nubs, in
addition to nine explicit PMGR-parent function records on eight nodes.
The nine-function count alone therefore understates the dependency surface.

Original platform dispatch at `0x804b123c` creates concrete function classes
for clock-gate, power-gate, CPU-idle, assert-reset and performance-advice
operation tags. Subclass dispatch at `0x80788f2c` adds its own operations.
The archived explicit demands include CPU `function-cpu_idle`, the arm-io
parent's `function-clock_gate`, storage/camera/IOP/audio reset helpers,
graphics performance advice and the PMU suspend helper. The first observed
CPU-idle lookup at `0x804ac1c8` in retained timer evidence establishes an
actual demand; this study does not establish a complete dynamic order.

At `0x804b26f0`, after subclass hardware setup, the superclass publishes the
function-parent property through `0x804ac6b0`, makes the service visible,
then requests `function-voltage_domain%ld`. The archived PMGR voltage function
points to the Apple PMU parent; publishing PMGR can therefore expose the next
unimplemented PMU dependency. A native fixed-clock policy must not request a
Samsung/Apple voltage transition it cannot perform.

## Genuine A64 route with the CPU clock held

Use an original exact-build frontend with a fixed current CPU state and
explicit hardware admissions. Preserve the original demand records; reject
unmapped clock IDs, reset lines, power domains, DVFS/voltage transitions and
deep-sleep requests. Creation failures need a non-fallback error and null
object, as in the GPIO provider, rather than stock's generic fallback on
`kIOReturnUnsupported`.

Separate three real contracts: read current CPU clock state, architectural
CPU idle/wake, and owned peripheral clock/reset leases. A64 CPUX PLL is at
CCU offset `0`, with CPUX parent mux at `0x50`; peripheral clocks have
independent gates/resets. CPUX's defined parents include the 32 kHz oscillator,
24 MHz oscillator and CPU PLL. Read and decode the selected source; do not
equate CNTFRQ with CPU frequency.
[Linux v6.12 A64 clock driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)

The current pinned QEMU source supports reads at CPUX `0`/`0x50`, plus
selected bus/peripheral fields. It resets the two CPUX words to zero and
supports only one explicit CPU-PLL programming value. Reset-zero is a
**source-derived expectation**, not a captured live CCU snapshot. A zero
parent selection denotes the defined oscillator path, not evidence of the
phone's inherited CPU frequency. This QEMU model does not establish a
physical CPU instruction-rate measurement. Unknown CCU reads return zero
with a guest-error log in this model, so a new provider must admit only
source-verified registers and never interpret an unsupported read as data.

A read-only CPU query can preserve its PLL/mux bit for bit. A genuine
CPU-idle function can use architectural WFI and the already working timer/GIC
wake path, once its stock call/return ABI is bound. It must not claim a deep
power state. Critical CPU clocks must never be gated. Peripheral mappings
can reuse the original checked ownership/readback/rollback policy from the
accepted native USB/storage/display backends, with new 10B500 bindings and
an explicit stock-ID to real-A64 capability map. Those leases must not write
CPU PLL, CPUX mux/divider or CPU-voltage controls.

The fixed policy should own its initialization and lifecycle; calling full
Samsung start or enabling inherited DVFS/DVC and replacing only four raw
accessors is insufficient. Native fixed-state query/idle semantics and safe
unsupported results are feasible. Complete peripheral parity, stock caller
failure handling and normal BSD progress remain unproven.

## Smallest next acceptance gate

First finish the exact CPU-idle function object's call/return and ownership
ABI and the stock clock-query caller contract. Then propose one bounded
original fixed-clock-provider candidate: real read-only A64 CPUX/bus snapshot,
verified function-parent publication, and one actual stock CPU-idle request
executing WFI and returning after a genuine stock timer interrupt. Every
unmapped request must fail explicitly and be logged. CPUX PLL/mux and voltage
must remain unchanged; no Samsung PMGR mapping or fabricated register value
is admissible. Capture the next real wait/fault without pruning consumers.

Synthetic tests must establish forbidden CPU/voltage writes, admitted IDs,
null/error creation, partial-start cleanup and stock ABI/interworking before
that run. A standalone “controller published” marker cannot establish clock,
idle or power-management acceptance. Normal banner, BSD/root, launchd and
stock restart remain later gates. No implementation or new run is authorized
by this read-only study itself.

Private original slices, focused disassembly, literal/import resolutions,
tree inventories and hashes are under ignored
`work/ios6-qemu-20261007-001/performance-static-001/`. Original kernel SHA-256
is `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78`;
AppleS5L8920X slice is
`36b6e434327b4ab66624729f54b8ca7f85c831f67371ca683fca2d66bdd2fd19`;
performance start (700 bytes) is
`6e22f0bf2c00907067e470e8d8aa0e8580b8d0a91ef7946dd73f09a882a33a3f`;
four raw accessors begin at `0x8078a088`. Evidence labels and unresolved ABI
boundaries are retained in the study receipt. No Apple bytes are committed.
