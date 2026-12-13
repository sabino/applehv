# 7E18 graphics cache policy and elapsed-time measurement

7 October 2026. This is an exact-build investigation and an optional original
display diagnostic. No memory attributes, Apple userland text, CPU clock or
accepted profile were changed. Root owns all phone trials and recovery.

The 4A102 hook cannot be copied mechanically. It clears a bit flag for a
reserved CoreSurface pool. 7E18 interprets the first stack argument to
`pmap_enter` as an enumerated cache selector. The useful first experiment is
to measure the accepted 7E18 display path, then inspect the actual source
translations and every relevant alias before selecting a policy change.

## Original firmware and accepted configuration

The original 7E18 kernel input is
`work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`,
SHA-256 `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Ghidra inspection uses `/kernel.independent.macho-f13200`, cross-checked
against the local Mach-O bytes and LLVM Thumb disassembly. The private
`work/graphics-cache-20261007-001/static-receipt.json` records exact guards;
`ghidra-static.json` retains the underlying inspection.

The current accepted baseline is
`work/emmc-boot-20261006-001/iphone313-emmc-camera-adopt1`: enlarged RAM,
corrected entry table, battery and inherited camera-rail adoption. The shared
binding reserves default-surface PA `0x57f00000..0x57f96000` and panel
scanout PA `0x47c00000` with a `0x3f5000` allocation. Default-surface
size is 614,400 bytes. The guest's 320×480 image is expanded to 640×960 and
centered at (40,240) in a 720×1440 panel. Each normal source presentation
reads 614,400 bytes and writes 2,457,600 visible pixel bytes.

The accepted 4A102 implementation is separately pinned by
`work/owner-feedback-20261005-001/graphics-cache-compare.json`.
Its entry hook at `0xc0059aee` changes only physical page numbers
`0x58000..0x58c00`, clears the original 4A102 flag mask 4 and resumes the
replaced Thumb prologue. Its display binding retires one exact former Device
alias after verifying the old descriptor and table identity. These addresses
and bit-flag semantics are evidence for that build only.

## The exact 7E18 selector contract

7E18 `pmap_enter` at `0xc006056c` accepts pmap, VA, physical page
number, protection, cache selector and wired state. The fifth and sixth
arguments are stack words at entry offsets 0 and 4. At its inspected selector
load, the fifth argument is at `sp+0x38`. The selector is masked with
`0x800000ff`, subtracts 2 and enters the original compiler's inline branch
table. The original 16-byte entry guard is SHA-256
`c1bdf8ce4d3e41884383550e36bd2a6f4700142866c7f7d01aab5f13c857f7d7`.

| Selector after masking | Original branch | Attribute bits added to the small-page base |
| --- | --- | --- |
| 2, 3, 4, 5 | `0xc006077a` | `0x0c` |
| 6 | `0xc006082e` | `0x41` |
| 7 | `0xc0060828` | `0x01` |
| 8 | `0xc0060822` | `0x08` |
| Other values, including the masked high-bit variants | Default `0xc006077a` | `0x0c` |

The base includes page PA and type/NX state. Protection, kernel/user
permissions, PV bookkeeping and TLB/cache-maintenance paths are handled later
by stock code; the table above does not replace that logic.

Stock `IOMapPages` at `0xc005965c` translates mapping option bits
`0x100→7`, `0x200→11`, `0x300→2`, `0x400→6`. Otherwise it calls
`IODefaultCacheBits` at `0xc005964c`, which forwards the physical page
number to `pmap_cache_attributes` at `0xc005fee4`. That function returns
7 when pmap is not initialized or the PA is outside its first/last allocator
bounds. Inside the allocator, stored metadata selects 6, 7, 8 or 2.
Thus `cache_arg & ~4` is not a justified 7E18 adaptation.

The panel binding deliberately calls `pmap_map_bd(...,3)`. Its original
7E18 implementation writes PA plus `0x13`, cleans the page-table entries and
flushes the relevant TLB range. Peripheral MMIO and the DMA scanout mapping
must retain their current policy until a separately proven coherency design
exists. Calling a mapping “Device” in the source does not establish its
effective architecture attributes without SCTLR/remap and descriptor checks.

## A preserved QEMU mapping, with its limits

Read-only inspection of the older
`stage4-display1/minimal-clcd1/run4-frames` snapshot finds the active source
at kernel VA `0xecbe1000` backed by PA `0x57f00000`, with small-page
descriptor `0x57f00013`. SpringBoard has the same physical page at VA
`0x00621000`, descriptor `0x57f00833`. Both have TEX=0, C=0, B=0;
that snapshot's SCTLR is `0x00c5383d`, with TEX remapping disabled.
Under the architectural short-descriptor encoding this is Strongly-ordered.
The cache table and non-remapped encodings are consistent with a costly
out-of-allocator default-surface path. This is an inference, not a timing
result. [Arm architecture manual, table B3-10](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e).

This identifies the adapter's default surface in a prior QEMU snapshot. It
does not identify every later composited IOSurface, current enlarged-RAM
phone translations, or a current physical fixed graphics pool. The accepted
7E18 staging scripts and inspected tree do not establish that the legacy
`0x58000000..0x58c00000` pool is the live source region. The first-page
alias walk does not prove there are no aliases elsewhere across the full
150-page source span or in other tasks.

Before changing any policy, record the source descriptor and actual mapped
PA range for non-default, genuinely presented IOSurfaces as well as the
default surface; include kernel and producer task translations, SCTLR,
TTBCR, TTBRs and PRRR/NMRR when applicable. A read-only observation hook
may count actual pmap selectors for those verified PAs. It must preserve all
arguments and original instruction state, issue no mapping writes and avoid
UART inside the mapping path.

## Optional display timing diagnostic

Original `service.c` now accepts compile-time
`-DAHV_DISPLAY_PERF=1`. The ordinary build and explicit value 0 retain
byte-identical native objects for both 4A102 and 7E18, verified against
pre-edit builds. There is no binding-layout change and no new default code.
The private `timing-freeze2.json` records the source and bound-object hashes;
the enabled 7E18 relocatable object links with no unresolved symbols.

The diagnostic reads the existing physical counter and CNTFRQ without changing
either; the measured platform value is 24 MHz. It retains 64-bit sum/min/max
ticks and emits an initial partial report at four presentations, then at
64/128/192 presentations, capped at four reports. Provider stop can emit a
final partial report if budget remains. Its measurements are elapsed intervals,
which may include IRQs or preemption.

| Metric | Observed interval and limitation |
| --- | --- |
| `total` | Accepted queued presentation through stock swap completion; includes adapter bookkeeping and diagnostics |
| `source` | Sum of 480 descriptor-read helper intervals; includes first mapping, source access and existing helper diagnostics |
| `expand` | Sum of 480 CPU copy/2× expansion helper intervals; no DE2 scaling claim |
| `sync` | Scanout synchronization callback and memory barrier; early panel probes can contribute |
| `complete` | Stock completion callback; CPU completion, not hardware VBlank |
| `gap` | Previous completion to next accepted presentation; compositor, IPC, scheduling, idle and logging combined |
| `log` | Diagnostic report-call elapsed time; the current report appears in the next report's log totals |

Each normal source frame samples 32 pixels from the already copied row
buffers. `sampled_changes` counts successive differing fingerprints;
collisions and changes outside those samples remain possible. It does not
report an exact count of unique frames. Null fills are counted as
presentations but do not become source-read or changed-source samples.
Deferred blank-fade callbacks do not add completed-frame gap samples.
An interleaved/nested completion after the frame's begin increments the
`interleaved` counter instead of producing an unsigned gap underflow. Such
overlap prevents interpreting aggregate intervals as exclusive CPU usage.

There are 1,925 counter reads per source frame, plus two reads per report.
Counter and sampling overhead remains in the total interval; it is not
silently subtracted or called compositor time. The stock first eight source
checks and first ten scanout probes remain intact. Compare later samples
and equivalent workloads; a boot logo or mostly idle lock screen is not an
animation benchmark.

The focused suite passes twelve tests, including original pixel/ownership
fixtures, both exact-build bindings, 64-bit long gaps, unchanged-source
samples, null fills, bounded logging, and freestanding ARM builds. Host
timing fixtures execute under UBSan. The default bound-object hashes match
their pre-edit builds exactly. The initial frozen revision had not executed on the phone. Root subsequently
ran the bounded timing-only COW sibling; the result is recorded below.

## First acceptance and eventual policy gate

1. Stage only an isolated COW trial with early watchdog, finite timer pet
   lease, RTC T/F recovery and continuous UART. Keep the production entries
   unchanged. Obtain the early 4-presentation report; a complete
   64-presentation report is useful if the idle trial supplies enough frames.
   Require stock display/touch/battery progress, automatic Jumpdrive recovery
   and unchanged protected readbacks.
2. Treat the first timing run as a baseline. Repeat a matched moving UI
   workload before/after any later adaptation; keep CPU clock and diagnostic
   configuration fixed. Put visual smoothness, tearing and Camera/Photos
   checks on the owner list.
3. If source access dominates and fresh mappings prove the relevant source
   RAM and its aliases, prepare an exact-build original native adapter.
   A candidate can select the inspected normal-memory branch only for
   explicitly reserved CPU-composited source pages and the observed exact
   old selector. Preserve every other argument and all unrelated PAs.
   Install before any conflicting aliases become live, or coherently retire
   and recreate every proven affected alias with the stock maintenance
   sequence. Reject unknown aliases and DMA ownership. Do not change only
   the reader's mapping while the producer retains a different memory type.
4. If expansion/write dominates, investigate DE2 scanout scaling using an
   owned, coherent input buffer and documented plane/format contract. If
   the gap dominates, these timings alone cannot distinguish composition
   from idle, IPC or scheduling. Instrument a verified boundary before
   assigning cause.

No cache-policy hook is ready for production from this study alone. The
next concrete result is a guarded timing baseline and fresh source/alias
evidence; the legacy bit mask and pool bounds remain excluded from 7E18.

## Physical baseline and protected recovery

Root ran `iphone313-emmc-display-timing2` from eMMC with no SD and USB disabled,
a 16-second early watchdog, finite 120-second pet lease and RTC T/F recovery.
Launchd, presenting display, battery and enabled touch clients pass UART gates.
Three reports cover 4/64/128 presentations at actual CNTFRQ 24 MHz. The run
returns to Jumpdrive without buttons in 154.060 seconds and releases UART.
Full recovery passes 12 protected intervals and 503 boot files, FAT/HFS
checks and reserved-region exclusions. M68/N45/photos/the full 7E18 window
remain byte-identical. Automount resumes.

Frames 65–128 contain 64 source presentations with no newly changed sampled
fingerprint. Mean elapsed costs are total 12.694 ms, source 4.792 ms, CPU
expansion 7.814 ms, synchronization 0.000411 ms and completion 0.0382 ms.
Inter-presentation gap averages 12.864 ms and includes scheduling, IPC, idle
and rendering; it is not isolated compositor time. The previous report call
costs 72.397 ms, so diagnostic logging is also measurable interference.
Initial source/panel probes contribute to earlier totals. These mostly
unchanged idle frames are not an animation benchmark or visual smoothness
acceptance. No cache policy was changed.

The private `timing-measurement2.json` retains every 64-bit count/total and
window calculation. [Validation](../../validation/pinephone-display-timing-2026-10-07.json)
records hashes for the closed UART, run, measurement and recovery.
[The live-mapping plan](7e18-graphics-live-mapping-plan.md) identifies the
next kernel-source observation and the separate complete-alias gate.
