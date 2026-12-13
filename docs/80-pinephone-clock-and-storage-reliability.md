# Physical clock and writable-storage frontier, 27 September 2026

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [clean reboot](83-pinephone-uart-clean-reboot.md) and [touch](85-pinephone-touch-gate0.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

Active issue: AHV-024. The latest phone evidence supersedes the earlier
claim that physical root mount and launchd were still unseen. A usable
graphical phone and guest-file persistence remain unverified.

## Established physical results

The charged read-only control, private run 035, captured the original
`/dev/disk0s1 on / (hfs, local, read-only, noatime)` line and panic task
records for launchd PID 1 and launchctl PID 2. Both original guest filesystem
checks reported their volumes appeared OK. The subsequent writable mount
failed with permission errors; the eventual panic was at `0xc00cf6dc`, with
fault address `0x20`. Local symbol and instruction inspection places that
PC in `hfs_swap_BTNode`, reached through HFS buffer writeback during the
failed startup/reboot path. This locates the crash; it does not establish
whether the missing B-tree state arose from the mount failure, the SWP
exchange backend, or another earlier defect. Battery was 88% before this
run. The earlier uncharged resets still have no proven cause.

Physical run 038 completed one explicit write to unpartitioned LBA 2097152,
outside every filesystem and boot partition. CMD24, DATA_OVER, card-busy
completion, CMD13 and byte-for-byte CMD17 readback succeeded. Recovery
readback after reboot matched the pattern, and the original sector was
restored and verified. This is physical transport persistence, not an HFS
file or application-setting persistence test.

## Corrected clock description

The staged Apple tree still advertised a 62.5 MHz timebase, inherited from
the QEMU experiment. Jumpdrive's physical Linux boot reported the CPU
timer at 24 MHz. An unchanged native diagnostic bracketed `IODelay(1000000)`
with UART markers. The host observed 3.014805055 seconds with the old tree
(run 041), then 1.010080943 seconds with a four-byte tree correction to
24 MHz (run 042). Kernel, timer and storage module hashes were unchanged
across that control. These are host arrival intervals on the existing
serial capture, not exact CPU-side timing measurements.

[prepare_pinephone_timebase.py](../scripts/prepare_pinephone_timebase.py)
requires an exact source hash, expected old frequency and a retained
measurement-evidence file. It changes only the CPU `timebase-frequency`,
checks the remaining frequency properties, and emits isolated work files
and a report. It does not measure the frequency itself or modify the phone.
The measured value is explicitly caller supplied. Two synthetic tests cover
the exact changed bytes, unchanged inputs, hash/frequency gates and refused
output reuse. Match each QEMU tree to its independently established modeled
frequency. The later [emulator update](81-pinephone-qemu-physical-feedback.md)
defaults the PinePhone machine to exact 24 MHz and retains an explicit
62.5 MHz compatibility option for old trees.

Linux also enables its Allwinner counter erratum workaround on this phone.
The [pinned Linux timer implementation](https://github.com/torvalds/linux/blob/v6.18/drivers/clocksource/arm_arch_timer.c)
filters suspect A64 counter reads. Equivalent handling in the private XNU
counter binding remains a separate reliability task; the frequency test
does not establish freedom from counter glitches.

## Storage changes and their limits

The transport permits the explicit write opt-in when EXT_CSD CACHE_CTRL is
zero. A card advertising cache capacity while leaving the cache disabled
does not require a cache flush. Enabled cache remains refused. This matches
the enabled-state distinction in the [Linux MMC core](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/core/mmc.c).
The write path now samples FIFO/data completion at 100 microsecond intervals,
with a two-second delay budget, and card busy with a ten-second delay budget.
It records words transferred and separate FIFO, data and busy waits.
The physical clock correction is necessary for those delay budgets to mean
approximately the intended time. Poll/command overhead is additional;
command/read observation limits still are not absolute elapsed deadlines.

The new `order.c` ledger snapshots accepted writes under the queue lock.
Sync waits outside that lock until the snapshotted writes finish, reports
transport failures, and refuses a wait from the completion worker that
would deadlock on its own pending queue. Completed writes are accounted
before their callbacks. Later admissions are outside the snapshot. The
failure bit stays set conservatively for the life of the provider. The
freestanding builder now includes this implementation; adding it only to
host tests would leave the actual native module incomplete.

Writable private bindings must supply current-thread and yielding-sleep
callbacks. Inspection of this exact kernel shows that short `IOSleep`
delays may spin. The new private binding uses the kernel's timeout/wait and
thread-block sequence, as independently seen in its mutex-pause routine.
Host tests cover delayed completion, later admissions, failure propagation,
callback reentrancy and timeout. These tests do not prove kernel scheduling
behavior on hardware. Quiet modules retain write-failure details, including
the original storage caller's return PC and the rejected LBA range.

## Writable physical boot and next acceptance

Run 043 executed with writes only within data LBAs 575488 through 1624063.
Before staging, the full 512 MiB data volume and 293,588,992-byte root volume
were copied through the existing recovery console and verified against
independent recovery-side SHA-256 reads. The data copy passes the host
checker. The newer host checker reports legacy root folder-count findings;
no repair or metadata-bit change was applied. Root remains outside the
writable interval. The exact private preparation and backup receipts are
under `work/native-xnu-data-writes-20260927-043/`.

UART captured the root read-only mount at 233.46 seconds, the writable data
mount at 234.867 seconds, and original launchd `BOOT_TIME` at 441.442 seconds.
The 600-second observation has no CMD24/CMD17 failure, sync-failure message
or panic. This establishes early userspace on the phone, not a graphical
session or an explicit successful sync. There were 138 rejected root writes
to 135 distinct LBAs, from 2048 through 575462. Their saved return PC,
`0xc045597f`, identifies the original storage wrapper; it is not a process
stack or proof of which subsystem requested each write.

The missing BTServer log directories and `mach_init.d` warning also occur
in successful QEMU reference boots. An earlier data-only QEMU run likewise
rejected root writes and reached `BOOT_TIME`. One verbose reference logged
8,858 sector reads between the BTServer warning and `BOOT_TIME`; a quiet
UART interval at that point is not evidence of a hang.

That boot was initially left under an eight-hour host UART capture. The
subsequent power diagnostic boot reached `BOOT_TIME` and later reset into
Jumpdrive; see [chapter 82](82-pinephone-power-and-hfs-integrity.md) for the
current recovery state. The logger does not monitor temperature or shut the
phone down.
Candidate 044 permits block writes over root and data, from LBA 2048 through
1624063, while retaining the original read-only root mount. It also adds a
quiet progress line every 1,024 completed requests. It is built, but neither
staged nor physically executed. The saved recovery images cover both
filesystems. See the [compact evidence](../validation/pinephone-clock-storage-2026-09-27.json).

The later [QEMU continuation](81-pinephone-qemu-physical-feedback.md) executes
candidate 044 on a disposable card. A headless diagnostic reaches writable
data mount, then the legacy sleep loop. Cross-process sector readback passes,
but new root bitmap/header findings leave filesystem integrity and clean
reboot acceptance open.

Remaining storage acceptance requires a known file created by original
guest execution, successful sync, an independent guest boot that reads the
same bytes, and post-run filesystem checks. A changed sector or a successful
mount alone is insufficient. Root-media permission and filesystem mount
mode are separate controls; wider permission has not yet demonstrated a
clean reboot or resolved the earlier HFS panic.

Continue SWP permission/COW/fault/concurrency validation after storage is
stable. Then restore the native framebuffer provider in the physical tree
and connect real input interrupt delivery; the current UART diagnostic tree
and partial interrupt handlers do not establish a graphical boot or touch.

## Verification

The physical checkpoint passed 24 CTests and 382 Python tests, including the
freestanding native module build. The physical corrected-clock control
passed separately. Run 043 separately established the writable data mount
and launchd milestone through physical UART evidence.
No new graphical session, guest-created-file persistence, root write access,
or fully fault-safe SWP backend is established by these changes.
