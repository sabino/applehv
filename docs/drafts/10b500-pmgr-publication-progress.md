# 10B500 partial PMGR publication: passing software step, next GPIO demand

Date: 2026-10-07. AHV-058. This step implements the owner-authorized
QEMU-only candidate from [the frozen CPUIdle ABI](10b500-cpu-idle-clock-abi.md)
and [the executable-span plan](10b500-pmgr-executable-span.md).
Exactly one bounded, diskless QEMU guest run was performed. No phone,
physical storage, root/data image, network service or accepted profile was
accessed or changed. No shared source or firmware-input file was edited.

The original partial provider **published successfully** and removed the
previous Samsung PMGR register abort. Stock IOKit then progressed to a real
`AppleM68Buttons::handleStart` panic for absent `function-button_hold`.
The new CPUIdle function/setup path was **not observed** before that panic.
Normal startup banner, WFI/wake through this provider, reset, BSD/root and
launchd remain unaccepted.

## Original implementation and closure

New files are separate from the accepted 4A102/7E18 native frontends:

- `platform/native/ios6-10b500-pmgr/`: exact-build native frontend, portable
  admission/lifetime policy, and Thumb entry.
- `applehv/ios6_10b500_pmgr.py`: exact original span/vtable guards, context
  bounds and preservation of every unrelated staged-kernel byte.
- `scripts/run_ios6_10b500_pmgr_qemu.py`: isolated builder and synchronous
  composition over unchanged GPIO/timer runners, with the existing trace,
  immutable-input and free-space limits. No disk/NIC backend is attached.
- `tests/test_ios6_10b500_pmgr.py`, `tests/ios6_pmgr_frontend_test.c`:
  original synthetic guard, admission, lifetime, ABI and closure fixtures.

Only executable methods at `0x80788c64..0x8078a0a8` are replaced. The
whole original kernel, original 5,188-byte span and 1,104-byte vtable are
guarded; constructors, metaclass, destructor code and the original vtable
bytes remain unchanged. Native code installs its own private vtable at
runtime. Its 70 performance-specific slots are nonreturning demand traps
except the exact CPU setup, notification and policy-query methods. Start,
creation and lifecycle hooks are explicitly replaced; generic class/service
contracts remain stock. Unknown return widths never receive a guessed value.
Unused executable padding traps deliberately.

Creation admits only the typed CPU0 node with `reg=0`, the exact
`function-cpu_idle` name and its original eight-byte parent/tag record.
The original stock CPUIdle allocator, initialization and retain/free contract
remain in use. Rejected creation returns `0xe00002bc` with null output,
avoiding the stock generic fallback on `0xe00002c7`. The published provider
keeps the real metaclass identity needed by the stock function's cast.
Synthetic tests verify the native admission and lifecycle boundary; the
stock object's four retains are static firmware evidence, not dynamically
verified here because CPUIdle creation was not reached.

Admitted CPU setup supplies a lifetime-stable kernel-callback destination
and the stock zero/default values for additional PMGR policy state. It does
not copy Samsung's 30000 ns value or claim measured WFI latency. Notification
and query outputs write both halves of a zero extra interval; stock XNU
continues to own WFI and ordinary timer deadlines. No rate, hardware clock
gate, reset, voltage transition or deep-power state is admitted. There is no
MMIO mapping, CPU/PLL/voltage access, extra WFI, page-permission change,
driver/tree pruning or Apple userland patch in this provider.

Partial-start cleanup removes visibility and restores the frontend before
external functions exist. After any function has escaped, ordinary unload is
unproven: stop/free/destruction terminates explicitly instead of releasing
the callback storage. This is a deliberate boot-lifetime prototype; neither
ordinary provider unload nor clean restart is accepted.

## Preflight and single-run results

Five focused tests passed. They include ASan/UBSan checks for failed-stage
rollback, duplicate/foreign owners, allocation failure, non-fallback creation,
unknown cores and commands, exact info-field preservation, full-width interval
outputs, refusing teardown with escaped functions, all 70 extension slots,
real native compilation and independent span/vtable guards. Actual compiled
code has no WFI/WFE or privileged-register setup instructions and no MMIO-map
binding. Its context is `0x81001000..0x81001480`, entirely inside the existing
64 KiB execute-never reserve and beyond the measured GPIO data.

| Artifact / result | Exact value |
| --- | --- |
| Native code / capacity | `1646 / 5188` bytes |
| Code SHA-256, preflight and actual run | `df64c7a9733e5b998f84e80f3d4d2076abf242236edaf2b2da21e500d1ad5db3` |
| Staged kernel SHA-256 | `898f34c7546e6a60abc5727de569b3f5ba3563da553348c3a64745f200524734` |
| Staged tree SHA-256 | `e77b8547ef362b779cf41b9bcd44f35a70a5c1d2b630322ea743cf6a0bc950cc` |
| Run limit / termination | 20 s configured; stopped early at stock panic |
| Trace size | `7,430,018` bytes, below the 8 MiB bound |
| UART size | `3,730` bytes |
| Immutable original inputs | Rechecked unchanged by runner |

UART records original GPIO publication and native PMGR publication, then
more stock service starts. Timer samples at approximately `1.023/2.026/3.027`
seconds show `14/120/243` IRQs and the same numbers of returns, no unexpected
IAR, measured CNTFRQ 24 MHz, and thread-change counts `5/8/57`. This proves
genuine timer/scheduler progress; it does not prove CPUIdle setup or UI.

The native PMGR rejects Camera's `function-device_reset`; Camera records
null reset/sensor helpers and reports its missing external clock. The
diagnostic's `tag=00000000` denotes failure of the **exact eight-byte CPU
record admission**, not the actual reset opcode. Static tree inspection
confirms that ISP reset is a 12-byte record with parent `0x0f000000`, tag
`0x41525354`, argument `0x12`; that operation was never admitted.

The **terminal** stock panic is:
`AppleM68Buttons::handleStart failed to instantiate function-button_hold`,
caller `0x80988673`. Original Buttons demand remains a 16-byte record:
`0x0e000000`, `0x4750494f`, `0x1607`, `0x100`. The previously partial GPIO
provider honestly rejects that function with non-fallback error and null
output. No button readiness, signal, pin or interrupt success was fabricated
to continue. The mandatory ARMIO clock-gate demand identified in the prior
study remains another unresolved contract; this panic does not prove it was
satisfied or reached.

Normal `authentic_darwin_banner=false`; the version appears only in stock
panic metadata (`kernel_version_in_panic_metadata=true`). No data abort or
unsupported system-register exception was classified. PMGR setup lines are
empty, so no execution of its callback/setup path is inferred from the
publication marker. The runner's ordinary first-page module snapshots do
not include this provider's data at reserve `+0x1000`; no runtime context
snapshot claim is made.

## Retained evidence and next gate

Ignored `work/ios6-qemu-20261007-001/pmgr-preflight-001/` preserves original
code/build/real-guard receipts. `pmgr-publication-001/` contains UART, bounded
trace, original-source hashes, run report, staged work copies and numeric
next-demand records. `pmgr-publication-001-pmgr-build/` retains the actual
native build; the accompanying GPIO build is unchanged in scope. The
integration receipt hashes these artifacts and all new source/test/doc files.
More than 100 GB remains free; no existing evidence was removed.

Freeze this passing partial publication step. The smallest next missing fact
is the exact stock `function-button_hold` creation/call/output/interrupt ABI
and whether the modeled A64 PIO can truthfully satisfy the required signal.
Do not return a fabricated unpressed/held value or prune the consumer. CPUIdle
execution, mandatory clock-gate/reset admission and truthful rate queries
remain separate gates before banner/BSD. The single-run allowance is consumed;
this step makes no new execution or physical authorization.
