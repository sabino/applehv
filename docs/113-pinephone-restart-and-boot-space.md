# 113. PinePhone restart reliability and AHVBOOT capacity

The owner's 2026-10-05 priorities are AHVBOOT capacity (AHV-048), restart
reliability (AHV-047), selector redraws (AHV-046), then MPU6050 localization and
USB enumeration (AHV-036). The accepted normal 7E18 profile retains activation,
clean Camera and native final poweroff. Its timed reboot/watchdogs remain off.

## Verified rollback archive

AHVBOOT was 128 MiB at this archival checkpoint. Old M68 rollback folders sit beside `profiles/m68ap`, while
7E18 rollbacks sit inside `profiles/iphone313`. The existing verified archive
tool now supports both exact layouts and their real raw root/data intervals.
The default N45 partition-based check remains unchanged. Layout and profile
must agree; UART volume hash lines must match exactly.

The physical archive copied and verified 27 M68 rollback folders (48,755,604
file bytes) and one 7E18 watchdog rollback (79,168 bytes) into a new host archive
before deleting the corresponding AHVBOOT folders. It preserved all live
native/M68/7E18/selector top-level files and the current plus known-good rollback
for each OS. Filesystem allocation reclaimed 49,014,784 bytes: free space grew
from 3,999,744 to 53,014,528 bytes (50.6 MiB). GPT and root/data writes were not
performed. Both archive data checks used clean, fsck-verified read-only copies
and actual matching bounded UART root/data hashes. The complete 7E18 original
1 GiB rollback remains on the host.

Private receipts: `work/usb-device-7e18-20261005-001/boot-archive-002/`.
The first mount attempt stopped before archival because udisks had not yet
registered the re-enumerated AHVBOOT device. The retry waited for udisks and
checked the partition's exact start, size and read-only state before mounting.
Every hardware window resumes the exact udiskie/gvfs processes in a finally
block. All 14 intervals were then read again through O_RDONLY exports. Every region
except the intentionally changed AHVBOOT matched the preceding recovery,
including both complete OS windows, both physical GPT copies, N45/M68 root/data
and SD boot. Automount process identities and running states were verified.
The [compact archive record](../validation/pinephone-boot-archive-2026-10-05.json)
pins the receipts.

## Durable layout review and installation

Keep AHVBOOT's start and partition number; enlarge it to **1 GiB** within the
contiguous physical gap before the separately reserved M68 window:

| Region | First sector | Last sector | Planned change |
| --- | ---: | ---: | --- |
| N45 root | 2,048 | 575,463 | None |
| N45 data | 575,488 | 1,624,063 | None |
| AHVBOOT prior | 1,624,064 | 1,886,207 | Preserve start, contents and UUID |
| AHVBOOT installed | 1,624,064 | 3,721,215 | 2,097,152 sectors / 1 GiB |
| Remaining gap | 3,721,216 | 4,194,303 | Leave 231 MiB unused |
| Reserved M68 window | 4,194,304 | 6,291,455 | None |
| Reserved 7E18 window | 6,291,456 | 8,388,607 | None |

The original physical GPT listed only N45 root/data and AHVBOOT. Absence of M68/7E18
entries in that GPT did **not** make their raw windows free space. The reviewed
end is below M68; the selected profile paths and `mmc 1:3` route stay the same.

Before any approved migration: preserve and hash the old FAT image, primary and
backup GPT, and the entire expansion gap; inspect that gap rather than assuming
its contents are disposable. Prepare and validate the larger FAT32 image on the
host from verified live files and retained rollbacks. Show exact writes and
rollback commands before changing partition 3's size and GPT checksums. Keep
partition 1/2 starts, sizes and UUIDs unchanged; retain the AHVBOOT UUID. After
installation require full protected-region readbacks, FAT/file hashes, selector
recovery, and the accepted 7E18 boot. No CPU clock change is involved.

Per-OS boot files inside each OS window are a longer-term alternative. The
current U-Boot route reads FAT on physical partition 3; it cannot read the
isolated HFS/raw-window boot files through that route. A new reader or reserved
per-window FAT layout would change routing and rollback behavior and needs its
own design. The 1 GiB AHVBOOT proposal is the smaller near-term change.

The owner deferred growth on 2026-10-05 while 50.6 MiB is available. A future
migration must also add physical GPT entries covering the complete M68 and
7E18 windows as reserved, non-automounted types, with matching persistent
udev no-automount rules. The entries describe the existing windows; they must
not move or format them. The gap inspection, exact GPT writes and rollback
commands must be shown to the owner before any GPT write. Approval is
conditional on that review, not a current authorization to repartition.

On 6 October the owner requests the concrete migration review after the
isolated hand-test profiles reduce free space to 5.66 MiB. Preparation now
backs up the old FAT/GPT and entire populated gap, builds and verifies a larger
FAT32 image preserving every file, adds reserved entries and the scoped host
rule in draft, and simulates exact writes plus rollback. The gap contains old
Linux remnants. The [sealed review](118-ahvboot-growth-review.md) lists six GPT
sectors and rollback commands. No raw growth write or rule installation has
run at that preparation checkpoint; explicit approval of that concrete plan
was required.

The owner subsequently approved the sealed review. The 1 GiB FAT32 migration
and six GPT-sector writes now pass fresh protected recovery, both GPT CRCs,
all 215 boot-file/attribute checks and runtime no-automount checks for the
reserved M68/7E18 entries. Candidate free space is 899.75 MiB. The unchanged
selector boots from FAT32 and the owner accepts the retained 7E18 COW trial's
lock/home, touch and Power-slider shutdown. Post-hand fresh recovery now
passes all 14 intervals, all 215 files and filesystem checks. The legacy
routing checks remain pending; no fallback or production profile was
changed. [Execution and current limits](118-ahvboot-growth-review.md).

## Restart investigation

The unpublished USB diagnostic released all resources twice, restored the raw
sensor probe, then requested BSD `boot(1, 0, 0)` from a delayed `thread_call`.
Launchd was only starting; no BOOT_TIME had been captured. UART reached
launchd's `reboot(RB_AUTOBOOT)` message, then remained quiet without MACH Reboot.
Owner reset recovered Jumpdrive. Full readback, clean root/data and saved photos
matched the preceding accepted halt recovery. Removing this early automatic
reboot avoids repeating that failed diagnostic; it does **not** fix restart.

A later frozen 1.1.4 QEMU regression with an explicit settled reboot did capture
MACH Reboot and unchanged media. Its earlier run did not. Distinguish those
runs from a physical restart acceptance.

Exact 7E18 inspection locates BSD boot at Thumb `0xc0125cd9`, shutdown notification
at Thumb `0xc01a69d5`, and the empty machine prepare routine at Thumb
`0xc0153f8d`. Boot uses the kernel funnel, shutdown notification, process
shutdown/sync/unmount, network shutdown and host reboot before the final native
machine path. Ghidra's nonreturning printf annotation omits parts of this flow,
so raw disassembly establishes each call boundary. The original diagnostic
wrappers record entry/return around the stock calls, including sequence, thread,
IRQ state and four argument words, retaining return values and cleanup.

The physical restart-trial3 trace proves two concurrent shutdown callers. The
kernel worker entered BSD boot, signalled init and scanned processes. Launchd
then entered BSD boot on a different thread, skipped sync/unmount because the
first caller had already changed the global wait state, and reached host reboot.
Neither call completed the observed reset. A missing `MACH Reboot` string alone
does not locate the final stall: this exact kernel's halt routine calls a
printf-argument consumer in place of emitting that stock string.

The isolated restart-trial4 requests SIGTERM on retained init, releases the
reference and returns from the worker. The physical trace then records a
single BSD caller: launchd completes process shutdown, stock sync and unmount,
and observes zero busy buffers before entering host reboot. Reset still does
not occur. This corrects the competing shutdown request but does not establish
restart acceptance. The competing kernel `boot()` request remains an explicit
reproduction mode only; the accepted normal profile is unchanged.

Exact static inspection follows host reboot through `halt_all_cpus`,
`PEHaltRestart`, the original native restart adapter, its authoritative storage
drain, and the HVC/EL2 reset request. A new private candidate adds call/return
markers around the original native drain/reset calls, plus CPU mode and
read-only lifecycle state. Its native-module hashes and entry prefixes are
guarded independently of the stock kernel. That initial candidate was built while the owner was away. The owner-return
trials below add the explicitly authorized final-stage reset fallback. No
stock shutdown stage is skipped; the runtime watchdog stays disabled.

Both physical trials needed owner reset. Their subsequent full read-only
recoveries found clean root/data and the same complete 7E18 image, preserving
the saved photos. All protected intervals matched; AHVBOOT alone changed for
the separate diagnostic profiles. Each UART reader closed with a remote
acknowledgement before recovery, and automount was resumed and verified. After
the owner left on 5 October, the phone was left in verified Jumpdrive and
further restart boots were paused. The
[compact localization record](../validation/pinephone-restart-localization-2026-10-05.json)
pins the traces, recovery and prepared candidate.

The corrected TWI1 pin lease accepts A64's disabled mux value 7 and rejects
interrupt mux value 6. During restart-trial4 the real MPU6050 answered identity
`0x68`, produced one sample `(888, -2160, 57504)` and returned retryable
data-not-ready on the following request. Cleanup restored the original state.
This is raw sensor progress; phone-axis calibration and stock rotation remain
pending.

The final source checks pass 60 CTests and 604 Python tests. A fresh frozen
1.1.4 QEMU regression reaches its display client and `MACH Reboot` at 92.79
seconds, with zero fatal panics and the backing disk unchanged. That scoped
boot/reboot check passes; the broader camera helper remains false because its
unrelated published-camera marker is absent. Neither result proves physical
7E18 restart.

First acceptance: two explicit 7E18 restarts reaching stock unmount and final
native reset, then selector-to-Jumpdrive recovery, with clean data and protected hashes;
repeat the frozen 1.1.4 scoped reboot regression.

## Owner-return final reset net, 5 October 2026

The shared A64 backend now arms WDOG0 for two seconds after successful native
storage drain, before HVC. Mapping preparation does not arm it. Failed drain,
missing Device mapping or failed arm verification prevents the reset request.
The caller retains the authoritative storage cleanup. Normal runtime and the
old three-minute watchdog remain disabled. Numeric register provenance is the
[pinned Linux watchdog driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/watchdog/sunxi_wdt.c)
and [A64 device tree](https://raw.githubusercontent.com/torvalds/linux/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi).

The first physical trace faulted before shutdown because the new mapping
callables omitted their Thumb state bits. Both now match the existing
exact-kernel input bindings; a rejection check covers either state-bit error.
The owner reset recovered Jumpdrive. The immutable full readback is retained.
Host fsck repairs exactly five private-data sectors (2,560 bytes), including
catalog/bitmap/header metadata; all seven saved image hashes match before and
after. Bounded preimage-checked writes restore only those sectors. Complete
1 GiB readback equals the retained window with the fsck data copy substituted.
Root, M68, N45, GPT and the other protected intervals match.

The corrected physical trace records one stock shutdown caller, successful
sync/unmount, zero busy buffers and native drain result zero. It then arms
WDOG0 and requests HVC reset. BL31 appears 2.516 seconds later without an owner
reset, consistent with fallback recovery. The explicit trial record routes to
Jumpdrive. Its full readback is clean: both fsck checks return zero and both
volumes retain the clean bit. This proves automatic final-stage recovery;
it does not prove successful firmware reset or ordinary selector behavior.
The last captured CPU state is SCTLR `00c5383d`, TTBCR `2`, TTBR0/1
`50bbc018/50844018`, MPIDR `80000000`, SVC mode with IRQs enabled.

A small original EL2 diagnostic now targets the remaining route. Four guarded
initializer RAM words redirect the existing A32 reset slot to unused space in
the already cleaned native helper envelope. It prints ESR/SPSR/request/HCR,
VBAR and ELR through bounded UART writes, then invokes the unchanged qualified
PSCI handler. It changes no exception registers, signed userland text, clock,
GPT, accepted profile file or OS window. The physical log reads ESR `4a005253`, SPSR `60000013`, request
`41485652`, HCR `2`, VBAR `40083000` and ELR `c0834c20`. The tuple passes
the unchanged qualifier; firmware-call localization is still pending.
UART is indefinite through every hand test and closes with a remote ACK before
shell recovery; exact automount owners resume at the end of each run.

Checks at the corrected net checkpoint pass 62 CTests, 611 Python tests and
audit. The original A53 QEMU CPU fixture checks that the watchdog RAM sink is
already armed on actual HVC entry. Neither synthetic MMIO nor QEMU proves the
physical watchdog register behavior; the automatic phone recovery is the
separate hardware evidence. [Compact receipt](../validation/pinephone-final-reset-watchdog-2026-10-05.json).

## Direct EL2 reset and ordinary selector candidate

The firmware route stalls even on the qualified HVC tuple; a separate
read-only `PSCI_VERSION` call also does not return on this handoff. The new
original EL2 vector therefore checks the exact HVC/SVC request and requires
the already-armed two-second whole-system watchdog. It changes only WDOG0's
timeout to one second, preserves unrelated mode/configuration fields, reloads
the required key and waits for reset. It makes no firmware SMC call. Original
A53 CPU fixtures cover the accepted request and more than forty rejected
requests against an independent RAM register sink; this is distinct from
physical register evidence.

The final-reset-only profile prepares Device mappings during input startup,
keeps automatic runtime reboot/watchdogs off, and leaves stock BSD call sites
unchanged. Only after successful authoritative drain and fallback arming does
it clear the selector's failure record, leaving other records alone. The
confirmation diagnostic uses the same final reset/selector code with a single
launchd-directed shutdown request. Its initial recovery record is cleared by
that final path; the trial must observe the ordinary menu before UART returns
it to Jumpdrive. Camera/input, private-data writes and local activation remain
the accepted paths; Apple userland text and signing checks remain unchanged.

Captured U-Boot lacks `hash`. Earlier trial scripts printed that failure and
continued, so their proposed whole-RAM SHA checks were ineffective. The first
new guard also exposed two details on the actual board: CRC32 stores
network-order bytes, and the old hush parser does not preserve a multiline
`&&` chain. Deleting an already absent `bootargs` variable returns failure.
That attempt stopped before XNU and returned through the reviewed Jumpdrive
script; no guest data write occurred.

The corrected scripts compare the CRC's little-endian RAM word and gate each
step independently on a status variable. A failed check blocks all later
writes and `booti`. Empty boot arguments pass without a deletion request;
a failed deletion of a nonempty value blocks boot. Trusted staged files and
the UART-read script retain standard SHA-256 records. Host shell fixtures
exercise failure at each stage and an unavailable CRC32 command. The new
candidates are under `work/restart-el2-20261005-001/`; 62 CTests, 639 Python
tests and audit pass. The ordinary-selector confirmation and clean recovery passed on the phone;
final-profile installation follows with the back-buffer selector.

The physical confirmation completes stock sync/unmount, reports zero busy
buffers and successful authoritative native drain, clears only the selector
failure record, and enters EL2 with ESR `4a005253`, SPSR `60000013`, request
`41485652` and HCR `00000002`. SPL begins 1.084 seconds after the EL2 marker,
then the ordinary selector appears and makes its default 3.1.3 choice. UART
then requests explicit Jumpdrive recovery. No physical reset is needed and
there is no runtime watchdog. The legacy capture template's `MACH Reboot`
banner gate remains false: the direct reset does not print that stock banner.
The separate ordered-marker receipt records the actual acceptance criteria.

Both HFS volumes retain their clean bits and pass fsck without repair. All
protected root/data/GPT hashes match, and the full private 7E18 image is
byte-identical to the pre-run image
(`7e964cb228db2a8199837322ffa387ed3e92a1735689d3dcbec6aa12d884f98b`).
All four saved JPEGs and three screenshots independently decode with their
accepted hashes. Capture closes with remote acknowledgement before recovery;
udiskie/gvfs resume afterwards. The final-only normal profile is built with
the same direct reset and permanent two-second fallback, but has not yet
replaced the accepted boot files.
[Physical receipt](../validation/pinephone-direct-el2-reset-2026-10-05.json).
