# 106. iPhone OS 3.1.3: headless userspace startup

**Stage 2 passed: original SpringBoard starts headless.**
The isolated 7E18 guest runs dyld, its 96,100,617-byte shared cache, launchd,
launchctl and filesystem checks, then enters SpringBoard's main function,
UIKit and QuartzCore. SpringBoard aborts when its HID startup finds no window
server display. This establishes application startup and the display frontier,
not a sustained SpringBoard session, rendered home screen or usable phone.
The [validation record](../validation/pinephone-iphone313-userspace-2026-10-02.json)
keeps those observations separate.

This continues [stage 1](105-iphone313-native-storage.md) under AHV-033.
The first stage-2 action was an immutable root/cache SWP inventory. No new
PinePhone hardware model is added. No display service or success response is
fabricated to suppress the observed assertion. The remaining native display
work belongs to the physical port.

## Instruction inventory and observed traps

The scanner reads and rehashes all 12,141 extracted files, totaling
434,131,533 bytes, including 409 inert symlink payloads. The shared cache has
273 image records, 231 distinct Mach-O headers and 42 aliases. There are 162
standalone Mach-O files. The inspected images are little-endian ARM32 with
the ARMv6 CPU subtype.

Scanning every byte produces 45,701 raw mask matches. Mapping boundaries,
alignment, instruction sections, symbols and surrounding ARM/Thumb decoding
reduce these to four confirmed ARM SWP sites: dyld's lock/try routines and
the corresponding libSystem routines. All four use the same ordinary
word-swap operand pattern; no SWPB site is confirmed. There are also 57
identified Thumb byte coincidences and 26 probable Thumb coincidences in
stripped code. The latter retain their uncertainty in the candidate record;
they are not silently discarded as proven data.

The existing original decoder passes 1,425,187 synthetic cases under
AddressSanitizer and UBSan: exact-site cases, defined operand/condition
combinations, bounds and callback failures, passthrough and reserved-PC
controls. A separate conservative pass covers all 87 initial admissible
instruction-section candidates. This validates decoding and saved-state
updates. It does not establish kernel memory-exchange atomicity, VM fault
recovery or that each candidate executes at runtime.

The 115.425-second application run records 3,351 undefined exceptions and
3,351 paired user returns at 111 distinct PCs. Eighty-eight immutable
dyld/cache sites account for 3,147 events and decode as VFP operations.
Twenty process-local sites account for 58 events with VFP translation
records. Three reused low virtual addresses account for 146 events whose
current-process opcode attribution is ambiguous because QEMU's translation
log reuses addresses; each also has directly observed VFP instructions.
No confirmed SWP site executes in this trace, and no new non-VFP trap,
upper-D-register or NEON requirement is demonstrated. The kernel's stock
lazy VFP handling remains active. Earlier traces also show ordinary user
SVC and LDREX/STREX execution.

The saved user frame matches the common decoder prefix, but 7E18 obtains
the current thread differently from 4A102. The new bridge/backend uses
hash-selected bindings for that distinction. Its firmware integration is
part of the remaining pre-hardware gate. The old
copyin/copyout pair alone is not an atomic SWP implementation. Upper
D16-D31/NEON context support is not claimed for this ARMv6 corpus.

The new shared backend checks user read and write permission through
address-translation instructions while IRQ/FIQ are masked on the one
eligible CPU. It admits only explicitly listed Normal write-back RAM
translations, then uses a bounded exclusive exchange. Translation or
permission faults are handed back to the stock VM handler after restoring
the masks. Exhausting 16 exclusive attempts leaves the user PC and result
register unchanged so the instruction can retry. Device memory and
unapproved translations fall back to the original undefined handler.

The original backend probe passes word/byte exchanges, permission faults,
an original COW model, retry exhaustion and both bridge stack alignments.
It also detects an unexpected-undefined negative control. QEMU 11.1.1
executes SWP directly on its A53 model and omits short-descriptor PAR cache
attributes. Accordingly, the probe explicitly supplies a synthetic SWP
exception frame and fixture-only PAR attributes; it separately verifies
that the production backend rejects the incomplete raw PAR. Actual
translation-permission checks and exclusive instructions execute in TCG.
Neither real A53 SWP trapping, hardware PAR attributes nor stock XNU COW
handling is established by this probe. Production checks are not relaxed
to accommodate the emulator.

## Root policy and isolated writable data

One shared [partition-policy shim](../platform/native/pinephone-xnu-storage/PARTITION_POLICY.md)
uses the exact-kernel [binding table](../specs/guest/native-bindings.json).
It makes partition 1 read-only and preserves the original writable decision
for other partitions. The two builds supply the appropriate stack argument,
displaced assignment and continuation. Register, flag, stack and return
state are exercised by original A53 probes, including both stack alignment
cases and a wrong-slot negative control.

The new 3.1.3 logical disk contains the unchanged 433,274,880-byte HFSX root
and a separate 512 MiB data volume seeded from that root's own `/var`.
No 1.x data or setup state is imported. The logical disk has its own primary
and backup GPT inside a new sparse 4 GiB QEMU backing file. QEMU opens the
backing file read-only. Only the data partition is admitted to the existing
32 MiB RAM overlay; writes outside its window fail without physical I/O.

The guest's first root preen reports no write access and an inconsistency.
Its subsequent full read-only check reports the root volume OK; the data
check also reports OK. Mount output and inspected live IOMedia objects agree:
`disk0s1` is the read-only root and `disk0s2` is writable `/private/var`.
Both partition-shim counters show the intended original/result values.

The complete logical card hash remains unchanged. At the long-run capture,
2,658 transfers and all 318 submitted writes have completed, the queue is
empty, and 2,257 overlay sectors are populated. Overlay indexes, guards and
the disabled physical-write arm pass inspection. The earlier 36.861-second
run retains 42 completed 64 KiB reads in its diagnostic ring; the long run's
retained maximum is 20,480 bytes. A focused shared component test exercises
both emitted layouts with 64 KiB reads and writes, full-queue rejection,
retry, wraparound, FIFO ordering and exactly one completion for each
accepted request. Native worker saturation is not claimed from a runtime
that did not fill the queue.

Offline reconstructions are made only into new read-only work copies.
They reproduce a mounted filesystem stopped without unmounting. Host fsck
reports bitmap/header inconsistencies and exits 8. Pending filesystem
updates are a plausible explanation, but the capture does not prove their
cause or exclude a storage defect. This is not clean-volume acceptance.
No repair is applied and the source images remain unchanged. The
reconstructed catalog supplies the crash evidence below.

## SpringBoard reaches the display frontier

Ten persisted SpringBoard crash reports identify successive launchd child
processes. Their main thread passes through SpringBoard main, UIKit and
`SBStartHIDSystem`; other threads include QuartzCore and CoreMedia work.
All ten terminate with `EXC_CRASH (SIGABRT)`.

The immutable SpringBoard code and its Objective-C metadata identify the
exact assertion: `SBHIDInterface.m`, line 326, “No window server display
found”. It asks `CAWindowServer` for `serverIfRunning`, then `displays`,
then `count`; a zero result triggers `NSAssertionHandler` and the recorded
exception/abort stack. The evidence does not distinguish a nil server from
a nil or empty display collection. It does establish the missing window
server display as this abort's trigger. The assertion is preserved.

A separate DataMigrator crash is retained as an unresolved userspace issue.
It is not used as evidence for a CPU fault or silently treated as resolved.
There is no kernel panic in the bounded run, but that does not establish
complete application or service compatibility.

## Legacy regression and the next hardware gate

The same partition shim passes the 4A102 regression: root mount at 0.8 s,
AES service checks at 1.8 s, `BOOT_TIME` at 16.25 s, UI client at 23.46 s and
BSD reboot at 63.2 s. The run completes in 67.09 s with unchanged source
and logical-window hashes and no panic. Its root/data decisions match the
7E18 decisions.

An initial integration enlarged the legacy reserved-memory boundary and
hit existing early MMU and UART address guards. Those failed runs are kept.
The final integration places the shim in the already reserved gap between
storage and display, preserving the legacy page-table boundary and console.
The 1.x driver remains the same implementation; its accepted physical
profiles and data remain byte-identical.

The resident reset service now checks the exception class, instruction
length, HVC immediate and saved A32 SVC mode as well as the reset request
value. Reserved syndrome bits are ignored. An original CPU probe exercises
the unchanged handler with 36 synthetic exception-register inputs: 14
accepted requests reach the PSCI sink and 22 invalid requests park. That
probe does not establish real HVC routing. A separate 4A102 boot using the
new handler reaches the UI client and the BSD reboot/overlay-drain markers,
completes in 66.77 seconds with no panic, and preserves the backing-file
hashes. That runner stops at `MACH Reboot`; it does not establish delivery
of the subsequent reset request to EL2.

Continuing the unchanged candidate past that marker exposes a real handoff
failure: the guest issues the expected HVC, but the emulator enters the
EL2 vector at `0x600`, then repeatedly faults at `0x200`. Those destinations
imply an effective zero vector base; the installed handler is not reached.
The new cold-entry integration must set and verify the resident EL2 vector
base before either guest runs. The failed trace is retained separately from
the earlier boot/BSD-reboot result.

The original A53 lifecycle probe also passes cold entry, actual EL2 policy
readback, first MMU enable, a live table switch, cache-operation geometry,
idle/wake, blocked legacy resume and drained-reset cases. A deliberately
wrong cache-count control is detected. These are instruction and state
checks in TCG; physical cache effects are not established by the emulator.

Before any phone run, the diagnostic PPMR omission must be replaced by the
explicit one-CPU A53 cold-boot, cache/MMU, idle and drained-reset handling.
Unsupported ARM1176 low-reset and deep-resume paths must remain unreachable.
The original shared SWP/A53 implementations pass their focused host and
CPU probes. Their private firmware integration remains a pre-hardware
requirement; it is separate from the observed headless startup milestone.
The required full repository suite passes 48 CTests and 518 Python tests
with stable sources. The repository audit passes 1,044 source files, 194
JSON files and 152 Markdown files. ASan/UBSan remain enabled; LeakSanitizer is disabled
for the managed ptrace environment, and signing is disabled only in the
temporary Git test fixtures.

Physical staging has not started. The next
physical candidate must keep isolated 3.1.3 storage, preserve all accepted
M68/N45 regions and photos, and use the existing Jumpdrive preflight,
staging, readback and rollback procedure.
