# Native spinlock exchange

The remaining speed request targets the measured user `_spin_lock+4` SWP
hotspot. The original helper in `platform/native/pinephone-xnu-compat/`
uses ARM-state LDREX/STREX with retry and memory barriers. It writes one,
returns when the previous lock value was zero, and otherwise enters the
existing contention/yield continuation. The generic SWP fallback remains.

The installer takes caller-supplied, exact original instruction bytes and
VM callbacks. It suspends the task, creates a fresh nearby page without
overwriting a mapping, copies and verifies the helper, and makes its current
and maximum protection RX. It makes the entry page private through ordinary
VM COW, replaces only its first aligned instruction with an ARM branch,
verifies the full guarded prefix, synchronizes code, restores both current
and maximum protection, then resumes. Threads already stopped after the
entry instruction can finish the original function. A failed or partial
write is restored and verified before resumption. An unverifiable rollback
leaves the task suspended and reports an unsafe result to the integrator.
An inherited installation is recognized only after verifying its complete
helper, continuation and RX mapping.

A legacy shared-library submap can report current/maximum R/R while the
contained mapping is executable. The default installer rejects R/R. An
explicit integration option permits it only after the caller verifies that
executable mapping; temporary COW writing uses RW and restores R/R. RX entry
mappings use temporary RWX and restore their original rights. The fresh
helper always has current and maximum RX rights, including when inherited.

```sh
python3 scripts/build_pinephone_spinlock.py --out work/spinlock-new
```

The cross-build uses only original sources and creates a relocatable object
and the 44-byte helper template. Firmware-derived addresses, guards and
bindings remain private under ignored `work/`. This build does not stage
or execute firmware.

Host tests verify the single-instruction branch, retained instruction tail,
helper protections, inherited installation, mismatched guards, partial-write
rollback and failures at every transaction step. A guard may span pages;
only the aligned entry word's page is changed. A regression covers this
boundary. The initial cross-build and 31 CTests/448 Python checks passed;
the CPU-probe additions bring the Python suite to 451 passing tests.
Additional host controls reject inherited helpers with writable maximum
rights and exercise the explicitly enabled R/R submap case.

## Original CPU execution

```sh
python3 scripts/run_spinlock_cpu_probe.py --out work/spinlock-cpu-new
```

The original probe copies the exact 44-byte helper, supplies its own yield
continuation, and executes it in AArch32 user mode on QEMU's Cortex-A53.
Its explicit short-descriptor mapping uses legacy AP/TEX rules with Normal
WB RAM and caches enabled. It verifies acquisition, nonzero exchange writing
one before yield/retry, preserved r4–r11/r9/SP, and failed exclusive-store
semantics after CLREX. Unmapped and user-read-only controls fault only at the
expected helper instructions and retain the read-only word. An unexpected
Undefined negative control fails closed without resuming. Both controls
passed in `work/spinlock-atomic-20260930-001/cpu2/`.

The monitor-clearing check uses a separate LDREX/CLREX/STREX sequence; it does
not force the helper's retry branch or establish SMP contention. No Apple
code or physical device executes in this probe. Original-process VM
integration now passes the bounded QEMU check below. Physical trap-rate
measurements are recorded below.

The architecture references are Arm's
[ARMv7-A/R architecture manual](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e)
for short descriptors/exclusives and the
[Cortex-A53 technical reference manual](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519).
Arm also explains the lock/barrier relationship in
[Locks, SWPs and two smoking barriers](https://developer.arm.com/community/arm-community-blogs/b/architectures-and-processors-blog/posts/locks-swps-and-two-smoking-barriers-part-2).

## Original-process QEMU integration

A private exact-build integrator verifies both the R/R shared-library submap
and its contained RX/RX code mapping. It retains process/task/map references,
uses ordinary VM COW for the entry page, and calls the generic installer from
a kernel thread in this historical trial. That bundle enables after a delayed polling window;
the disposable QEMU check deliberately enables it early through GDB.

`work/spinlock-atomic-20260930-001/qemu13-submap/` records 14 installed
processes, including original SpringBoard, with no reported transaction
failures. GDB verifies the live branch and exact helper in AArch32 EL0, then
steps through an exchange with old value zero, exclusive-store status zero
and the lock changed to one. This establishes execution, not an end-to-end
speedup, SMP behavior or equivalence of all QEMU and physical MMU attributes.

The original framebuffer client appears at 26.86 seconds. A UART reboot
request at 65.15 seconds reaches `MACH Reboot` at 69.97 seconds and exits
QEMU normally. The full data copy has its clean bit set and fsck exits zero;
the root hash matches the immutable input. Earlier unseeded runs reset
before installation, the RX-only integrator declined the outer R/R submap,
and an intermediate leaf-only protection attempt failed closed. Those
experiments remain private logs and are not acceptance results. The QEMU
startup race remains open. No physical execution is claimed by this check.

## Historical physical trial 19

Trial 19 on the owned original PinePhone reaches the framebuffer client at
32.5 seconds and enables the integrator at 106.2 seconds. It installs in
16 processes, including SpringBoard, Preferences and MobileNotes, with no
reported failed or unsafe transaction. The user confirms working
interactions and some difference in responsiveness, without quantifying it.
The session records 482 touch frames and no queue-full, request-failed or
panic marker. Volume Down saves a seventh valid 320×480 screenshot.

The last 20 heartbeat samples before enabling and the first 20 after the
initial 14 installations, before the first touch, are blank-screen idle.
Their median SWP rates are **964/s before and 1/s after**. The ranges are
99–11,308/s and 0–340/s; the latter includes a transition sample still
dominated by the original lock. This measures removal of trap overhead,
not a frame-rate or app-latency multiplier. Newly execed apps emit bursts
of the original SWP until a later process scan; Preferences and MobileNotes
are subsequently installed and the idle samples return to zero. The normal
integrator examines 16 PIDs per polling pass and cycles PIDs 1..512.

A UART reboot request at 270.0 seconds starts BSD shutdown at 272.1, reaches
`MACH Reboot` at 275.6 and Jumpdrive at 289.6. The full 512 MiB data copy
matches its UART SHA-256
`234e34fa7548d42dc192684baae773b77ca6e06d4bf4c09d72bc7ad09c8a66a6`,
keeps the clean bit and passes read-only fsck exit zero. The root remains
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Auto-Lock “Never” remains persisted (`SBAutoLockTime` and `SBAutoDimTime`
are both −1). Battery capacity is 38% and charging before/after. No PMIC configuration or
CPU clock changes were made. The latest source checks pass 31 CTests,
451 Python tests and audit.

[Compact evidence](../validation/pinephone-native-spinlock-2026-09-30.json)
pins the run, boot files and metrics. The private trial and full recovery
copy are under `work/spinlock-atomic-20260930-001/`. That bundle retained the accepted touch, brightness, button and recovery
changes, with exact previous boot files in its rollback folder. At that
checkpoint, matched app/input latency, frame-rate timing, shorter
exec-to-install delay, forced live contention and SMP acceptance remained
open. AHV-025 stays in progress for
its matched timing acceptance; the requested hot-lock replacement itself
is installed and physically exercised.


## Installation at process launch

The current integrator replaces the delayed PID scan with callbacks after
ordinary exec and shared-region mapping operations. The original operation
runs once; its error and return-value storage are preserved. Successful exec
and the stock exec-return convention trigger a readiness check. Shared-map
returns trigger that check even for an existing mapping; exact text and VM
guards, rather than the syscall result, decide whether installation is ready.
The callback retains the caller's task/map, quiesces its threads and reuses
the guarded private COW transaction above before returning to userspace.
There is no PID limit, periodic scan or startup enable delay. Public
`spinlock_launch.c/.h` contains the generic wrapper; exact-build syscall
bindings and guards remain private. Host tests cover callback order, stock
errors/return values, disabled mode and failed exec.

Two final QEMU controls, `qemu8-launch-final-seed` and
`qemu9-production-launch`, install at 2.6 and 2.8 seconds, before framebuffer
clients at 23.45 and 26.26 seconds. Both verify a live EL0 exclusive exchange,
reach clean Mach reboot and exit zero. Full data copies pass read-only fsck
with clean bits; both roots match the immutable input. These checks use the
known passing seed. Earlier fresh-seed runs reset, and the SPI2 tree aborts
before touch, including with the previous baseline. QEMU does not establish
physical replay or solve those boot limitations.

The production phone session `phone-launch-manual1` first records an
installation at 18.5 seconds, before the framebuffer client at 36.0 and input
consumer at 54.6 seconds. It records 35 installations, including new app
launches, with zero reported failures. No SWP heartbeat names the former
hot-lock site as its top PC; this sampled observation does not prove zero
traps at every instant. Other SWP sites retain the generic fallback. The
session has no panic, queue-full or request-failed marker and returns through
BSD/Mach reboot to Jumpdrive. The user reports working interactions and a
faster feel after waiting, but **slower behavior immediately after boot**.
That cold-start regression is unresolved. This production build has ordinary
physical input and no automatic replay or extra benchmark instrumentation.

## Repeatable physical OFF/ON UI timing

The original `ui_replay.c/.h` scheduler emits at most one event per poll,
waits for the real input consumer, and respects packet acknowledgement and
backpressure. Delays start from the previous delivered event so a CPU stall
cannot collapse a gesture. Compile-time input hooks feed the ordinary Z2
path; the normal build omits them. The private 203-event sequence repeats
unlock, Settings and Photos openings three times and performs eight list
drags. Four screenshots verify Home, Settings, the list and the offline
Photos grid during the physical OFF run.

`perf.h` records 64-bit frame-gap sums without censoring gaps above one
second. Timer lateness is sampled at callback entry against the requested
arm deadline, before callback work; it is not the earlier arm-to-arm
interval. Both probes and phase markers use the 24 MHz generic counter.
`check_spinlock_ui_ab.py` reports count, sum, mean and maximum for frame gaps
and timer lateness, plus SWP rates from cumulative trap counts divided by
actual sample intervals. It rejects malformed rows and excludes buckets
crossing phase boundaries.

Both physical replays complete all 203 events. Values below describe their
marked windows; intentional pauses contribute to frame gaps, so these are
not app-open latency or animation FPS. The OFF baseline and production
checkpoint were committed before completing this paired ON replay.

| Phase | Mode | Gap samples | Gap sum / mean / max (ms) | SWP mean / peak (traps/s) |
| --- | --- | ---: | ---: | ---: |
| Unlock | OFF | 157 | 20551.63 / 130.90 / 6676.78 | 4716.75 / 16338.32 |
| Unlock | ON | 172 | 21173.65 / 123.10 / 6208.53 | 4.44 / 16.34 |
| Settings | OFF | 160 | 13762.68 / 86.02 / 3474.31 | 9012.96 / 42429.47 |
| Settings | ON | 160 | 13510.29 / 84.44 / 2860.47 | 12.80 / 94.34 |
| List scrolling | OFF | 288 | 17256.84 / 59.92 / 713.26 | 6948.18 / 11147.94 |
| List scrolling | ON | 304 | 18244.24 / 60.01 / 748.76 | 104.29 / 201.71 |
| Photos | OFF | 128 | 13256.44 / 103.57 / 4173.98 | 6997.86 / 36179.12 |
| Photos | ON | 120 | 13085.86 / 109.05 / 4415.57 | 5.99 / 27.71 |

| Phase | Lateness samples OFF / ON | Lateness mean OFF / ON (ms) | Lateness max OFF / ON (ms) |
| --- | ---: | ---: | ---: |
| Unlock | 660 / 780 | 16.75 / 13.97 | 1097.90 / 845.94 |
| Settings | 900 / 900 | 2.72 / 2.70 | 72.49 / 65.99 |
| List scrolling | 960 / 960 | 3.26 / 3.37 | 77.96 / 76.63 |
| Photos | 840 / 900 | 2.68 / 2.66 | 60.19 / 68.12 |

Mean SWP rates fall by 98.50–99.91% across these four windows. Mean frame
gaps change by −5.96%, −1.83%, +0.16% and +5.29%, respectively. This single
pair establishes a large reduction in trap overhead, but does not establish
a consistent UI timing improvement. The sample counts differ, and neither
frame gaps nor their sums are app-open latency. No repeated or randomized
order/cache control has been completed.

UART interleaving damaged 12 OFF and 8 ON gap rows; no lateness, SWP or phase
row was rejected. Counts, sums, coverage and excluded boundary buckets remain
in the compact evidence. Four screenshots from each run verify Home,
Settings, its list and the offline Photos grid. The benchmark bundles differ
by exactly one enable byte, and their launch module matches production.

The same 20 seconds before the first replay phase are a pre-action startup
control. Accepted OFF/ON gap samples number 49/60, with mean 140.86/104.71 ms
and maximum 1667.84/334.50 ms. Accepted timer samples number 240/240, with
mean lateness **46.26/45.85 ms** and maximum 1288.76/107.61 ms. SWP means are
7430.59/6.82 per second. Both runs retain high average timer lateness in this
window; this does not identify the cause of the user's reported cold-start
slowdown or establish an optimization regression. Framebuffer clients appear
at 36.6/35.1 seconds, while ON's first installation is at 12.5 seconds.
Instrumenting launch transaction duration and the display/work-loop schedule
is the next diagnostic acceptance, before claiming stable startup speed.

The ON run records 36 installations, zero failed transactions and no
heartbeat naming the former hot-lock site as its top PC. It completes replay
at 165.4 seconds and returns through BSD/Mach reboot at 172.7/174.7 seconds
to Jumpdrive at 190.3, with no panic, queue-full or request-failed marker.
Forced live contention, SMP and matched app-open latency remain pending;
AHV-025 stays in progress.

The current source checks pass **34 CTests, 456 Python tests and audit**.
[Launch and paired timing evidence](../validation/pinephone-spinlock-launch-ui-2026-09-30.json)
records the current runs; private captures and recovery copies are under
`work/spinlock-launch-ab-20260930-001/`. The validated production bundle has an exact rollback copy in
`rollback-spinlock-launch-manual-20260930` on AHVBOOT.


The production session's full 512 MiB recovery copy also matches its UART
hash, keeps the clean bit and passes read-only fsck exit zero. Its data hash
is `01af4363f7dfb2d009dac12dc7419ca769645054c351fc9d810bd349f88c0e16`;
the root remains `a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Twelve saved screenshots are extracted. Recovery reports 37% battery and
charging. These results establish the exercised clean-reboot path.


The paired ON run's full 512 MiB recovery copy matches UART, retains the
clean bit and passes read-only fsck exit zero. Its data hash is
`2e8660cc0e9d6117db7ae29454cbf7b05ddf04bd85283e0776a8a0efc8891f45`,
with the same unchanged root. Sixteen saved screenshots are extracted;
the four new captures match the OFF run's intended screens. The ordinary
production launch bundle is restored after this check; the phone remains
in Jumpdrive recovery. Both production and replay ON bundles retain exact
rollback copies, and older copies are hash-verified into the host archive.
