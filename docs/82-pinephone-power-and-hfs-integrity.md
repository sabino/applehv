# PinePhone idle power diagnostic and HFS integrity, 27 September 2026

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [battery](86-pinephone-native-battery-and-power.md) and [brightness](88-pinephone-settings-brightness.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

Active issue: AHV-024. The automatic idle sleep request was reaching the
original XNU low-level `ml_arm_sleep` loop after early userspace. The current
diagnostic declines that one root-domain timer callback. It leaves direct
deep sleep intact, with a one-time UART entry marker, and emits a short
heartbeat from the original clock interrupt every 20 seconds. This is a
temporary keep-awake policy, not suspend/resume or a replacement PinePhone
power driver.

## Power control and observations

The private-image builder in
[`scripts/build_pinephone_xnu_power_diagnostic.py`](../scripts/build_pinephone_xnu_power_diagnostic.py)
checks both input hashes, each displaced instruction, the original clock
branch target and an empty output slot. It refuses timer offset
`0x4000..0x4fff`: a first QEMU probe placed code there and broke the early
bootstrap MMU table before XNU. The patch bytes are built from the original
assembly in [`platform/native/pinephone-xnu-power/diagnostic.S`](../platform/native/pinephone-xnu-power/diagnostic.S);
the builder neither reads a block device nor stages a phone.

QEMU run `work/native-xnu-qemu-power-20260927-003` proved that returning
directly from `ml_arm_sleep` is invalid: XNU panicked with “zombie
processor.” Run `008`, with the automatic idle-timer gate removed, reached
`BOOT_TIME`, printed `System Sleep` and the new `AppleHV: deep sleep entry`
marker, then stopped producing heartbeats in the original sleep path. Run
`005`, with the gate enabled and direct sleep preserved, reached
`BOOT_TIME`, produced heartbeats through its 140-second limit and emitted no
sleep marker or kernel panic. These runs used the headless diagnostic tree;
the full QEMU tree still reaches unmodeled legacy Samsung MMIO.

The user-provided Jumpdrive window allowed the already-reviewed one-shot
staging procedure to install only the checked kernel and timer diagnostic
on the phone, with private rollback copies and readback. Its storage policy
remained **data-volume-only**. Physical UART run
`work/native-xnu-physical-power-20260927-001` records root mount at 234.746
seconds, data mount at 236.552 seconds and original launchd `BOOT_TIME` at
260.418 seconds. During the 900-second observation, it printed 45
heartbeats, the last at about 886 seconds. It printed no deep-sleep marker
or kernel panic. The phone was left running. The heartbeat establishes that
clock interrupts and serial output continue; it does not establish a
responsive screen or successful wake from suspension. The earlier gate also
means this run cannot confirm that the phone itself would enter the original
low-level sleep routine when the gate is absent.

A subsequent **QEMU-only** revision replaces the silent early-timer return
with a Thumb branch to a one-time `AppleHV: idle sleep request` UART marker,
then returns to the timer callback's caller. An independently assembled
branch matches the builder's four patch bytes. With a fresh disposable card,
run `013` mounted both volumes, reached `BOOT_TIME`, printed that idle marker
once and eight heartbeats over 150 seconds, and printed no deep-sleep marker
or kernel panic. The root volume hash matched the untouched source; the data
check found only the two folder-count flags already discussed below. This
revision has **not** been staged on the phone, which remains on the earlier
silent-gate bundle. The next physical recovery boot can check the new marker
without allowing the low-level CPU-off path.

The continuing UART archive later recorded 196 heartbeats from that phone
boot. At 08:15:38 UTC, immediately after the last heartbeat, a short binary
burst preceded a fresh U-Boot/Jumpdrive startup. No readable XNU panic or
sleep-entry line identifies the reset cause. The Jumpdrive UART shell is
responsive; read-only partition hashes show the root still equals its
preboot backup, while the data volume changed. The recovery battery reported
14% and charging when checked. The USB device controller reported
`not attached`, and the host has no Jumpdrive block device, so a copy and
read-only fsck of the **current** post-reset data volume could not use USB.
No further phone boot or media write was attempted. Eight more sticky sync
failures, but no new rejected root requests, appeared after the initial
900-second capture and before the reset. The private
`work/native-xnu-physical-power-20260927-001/postreset-report.json`
retains hashes and the exact transition segment.

With USB data still detached, the Jumpdrive UART shell supplied read-only
copies of the current data volume's primary header, first allocation-bitmap
extent and alternate header. The primary header and bitmap each report
127,969 free blocks, versus 127,988 in the prior recovered copy. The
alternate header is byte-for-byte identical to both the preboot and prior
postboot copies; its older free count and `fsck` mount signature are not a
new discrepancy from this run. The primary header remains marked as not
cleanly unmounted. These small reads do not check the catalog, extents or
other metadata, and could not replace a full read-only `fsck_hfs`. The private
`work/native-xnu-physical-power-20260927-001/data-metadata-postreset-report.json`
records the source hashes and comparison. The USB block device remains absent;
a later chunked UART copy enabled full read-only fsck, described below.

## Why `disk0s1: unsupported function.` appears

Every one of the 138 physical `disk0s1: unsupported function.` lines in
this capture follows a storage request rejected with
`transfer-result=-7`, direction 2 (write), outside the allowed data LBA
interval `575488..1624063`. Requests include root volume-header and HFS
catalog sectors such as LBAs 2050 and 6744. The root is subsequently
reported mounted read-only, while `/private/var` is mounted writable.
Thus the message is the explicit root-write guard doing its job, rather
than evidence of an unsupported read or a failed eMMC command.

The rejected LBAs now identify the dominant root metadata operation.
Of 138 rejected writes, 129 target 128 distinct sectors at 16-sector
intervals from LBA 11408 through 13440. The original root has no HFS
attributes fork. On a disposable root-writable QEMU card, that fork becomes
1 MiB (256 HFS blocks) at HFS block 1170, exactly the rejected physical
range; its B-tree header declares 8 KiB nodes. Those 129 attempts address
the first sector of each new node. The other nine attempts touch the root
volume start, headers and catalog sectors. A host `fsck_hfs -p` run on a
disposable copy of the original root did not create this fork, although
its version need not match the guest's. The private
`work/native-xnu-root-fsck-origin-20260927-001/root-write-origin-report.json`
records the sector comparison. This identifies HFS attributes-tree
initialization, but not the guest process or call path that requested it.

QEMU run `007` allowed root writes only on a disposable card. Its root
catalog gained `.Archived_Directories` and entries under
`/private/var/tmp/launchd/sock`, while its volume header became dirty and
the post-run bitmap/header check found new inconsistencies. This confirms
that the guest actually attempts root metadata changes, including during
early filesystem/userland startup. The initiating caller and mount state
when the writes were issued remain unknown; UART completion order alone
cannot settle that. The data mount
message does not prove every `/private/var` path was resolved through the
data volume at the time of those attempts.

The installed `/private/etc/fstab` requests read-only `/` and a writable
`/private/var`. On the disposable root-writable card, launchd's new
`/private/var/tmp/launchd/sock` entry is in the **root** catalog, while the
data catalog has `/tmp` but no `launchd/sock`. This strongly suggests launchd
creates that socket before the data mount covers `/private/var`; the root
mount listing alone cannot show whether earlier writes used a writable
mount or raw-volume access. The catalog and UART do not timestamp the mount
transition precisely enough to prove that ordering by themselves.

Four later physical `AppleHV MMC: sync failed reason=1` lines are also
real. In the current provider, reason 1 means the session-wide
`write_failed` flag is set. The rejected root writes set that flag; a later
sync consequently returns an error even after its accepted-write queue
drains. There is no separate data-write failure in this UART capture, but
the global flag prevents treating these sync calls as successful durability
barriers. Root writes must stay disabled on the phone.

## Filesystem checks and persistence boundary

The post-boot physical data-volume copy from run 043, taken read-only in
Jumpdrive and verified by source/host hashes, was checked again with
`fsck_hfs 540.1-Linux -fn`. It exits 8 because catalog folder ID 33 lacks
`HasFolderCount`; bitmap and volume-information stages show no reported
error. The older QEMU data copy has that finding for IDs 32 and 33, and a
second QEMU boot of its disposable card still has only those two findings.
They may be legacy-format compatibility issues, but exit 8 is not a clean
filesystem acceptance. No repair was made.

The **current** post-reset physical data volume was subsequently copied
read-only through Jumpdrive UART in 128 independently gzip-checked 4 MiB
chunks. The assembled 512 MiB image's SHA-256 matches the direct hash read
on the phone (`6969c903…22f785`). Full read-only `fsck_hfs -dfn` exits 8
for the same `HasFolderCount` flag at catalog ID 33; it reports no bitmap or
volume-header error. This is a complete check of the latest data copy, but
not a clean filesystem acceptance. No repair or phone media write occurred.
The private `work/native-xnu-physical-data-fsck-20260927-001/postreset-full-fsck-report.json`
records transfer and fsck hashes.

Host-side file readback across the two physical recovery copies found the
same 381-byte `.GlobalPreferences.plist` hash. The latest copy also has a
new 65-byte `com.apple.mobilecal.plist` with the same content hash seen in
QEMU; it was absent from the earlier physical copy. This shows data persisted
through the later abrupt reset. Physical sync calls after the rejected root
writes had a sticky failure status, and the reset was not a clean guest
restart. Guest-initiated readback and the requested
write–sync–clean-reboot–compare acceptance remain open.

Two independent second-boot QEMU trials, runs `009` and `010`, remounted
both volumes. In each, the original guest-created
`com.apple.mobilecal.plist` (65 bytes) retained the same catalog ID, extent
and SHA-256 as on that card's first boot. Run `009` printed five heartbeats
in 100 seconds; run `010` printed eight in 150 seconds. Neither emitted
`BOOT_TIME`. Read-only data checks after both runs report only the same two
folder-count flags (IDs 32 and 33), with no bitmap/header mismatch. These
trials establish host-side file readback after new QEMU processes, not a
guest-initiated read of that file or a healthy repeat boot. Both first
processes were stopped without an explicit guest sync or clean guest
restart. Single-user `-s` was tried separately, but this image repeatedly
failed to execute `/bin/sh`, so it did not provide a safe sync command.
Read-only catalog inventory also found no `/bin/sh`, `sync`, or `reboot`
executable in this installed root image.
The requested write–sync–reboot–compare acceptance remains open.

A separate root-and-data-writable control used a reflink copy of run `007`'s
card with the same power kernel/timer and the broader QEMU-only storage
candidate. Its second 150-second boot, run `011`, **did** reach `BOOT_TIME`
with eight heartbeats and no rejected root write. This makes the root-write
guard a credible cause of the missing marker on the two data-only repeat
boots, but does not identify which write is necessary. It is not permission
to widen phone writes: the second writable run's root bitmap caught up with
the header (both report 5,575 free blocks), yet read-only fsck still exits 8
with a volume-header repair need. Debug output identifies a lagging
`nextCatalogID` and an attributes-file clump-size mismatch. The first run's
256-block bitmap/header discrepancy and the second run's header discrepancy
may be effects of unclean guest stops or a write/sync bug; a controlled
shutdown is needed to distinguish them.

Extending the root-writable control for another 600 seconds (run `012`)
did not clear the header findings: it reached `BOOT_TIME`, kept 30
heartbeats and still reported the same `nextCatalogID` and attributes-file
clump-size discrepancies, although header and bitmap free counts agreed.
This rules out a short delayed bitmap flush as the whole explanation; it
still does not replace a guest-initiated sync and clean shutdown test.

QEMU run `015` tested its `system_powerdown` command on another disposable
root-writable boot after `BOOT_TIME`. QMP acknowledged the command, but the
guest did not exit, print shutdown/sync evidence or enter sleep during the
next 40 seconds. The runner eventually terminated QEMU. Thus QMP
`system_powerdown` is not a clean-restart path for this partial machine.

A private **QEMU-only** storage build added a UART line on successful calls
to `ahv_mmc_sync`, leaving the phone and tracked storage source unchanged.
From a prewrite card, run `019` mounted both volumes, logged 14 successful
sync calls, six heartbeats and one idle-sleep request marker, but did not
reach `BOOT_TIME` in 120 seconds. Its uncleanly stopped root copy acquired
new bitmap under-allocation and `nextCatalogID` header findings; the data
copy retained only its earlier folder-count flags. A 240-second fresh-card
repeat (`020`) logged 14 sync calls and 12 heartbeats, again without
`BOOT_TIME`. Run `021` from a previously written data card logged two sync
calls before its UART progress stopped. On a separate stale card, the
instrumented run `016` and original-module control `017` stopped at the same
UART point, so that particular stall was not caused by the success marker.
These runs are diagnostic and do not supersede the earlier `BOOT_TIME` runs.

The current `ahv_mmc_sync` implementation waits for accepted writes to leave
its asynchronous queue; it has no explicit MMC media-cache flush. The
successful calls show that the guest invokes the storage sync entry, but
none of these runs cleanly unmounted HFS or rebooted under guest control.
They therefore do not resolve whether the root metadata findings come from
write ordering, missing media flush, or an unclean guest stop. The private
`work/native-xnu-qemu-power-20260927-016/sync-probe-report.json` retains
the individual run and fsck receipts.

## Direct guest sync, reboot and readback probes

A disposable root-and-data-writable QEMU card executed a launchd job using
`/bin/launchctl shutdown`. The job ran, but its stderr was
`launch_msg(): Socket is not connected`; QEMU did not exit. A small ARMv6
probe placed in the entry of the *existing* `/usr/sbin/daily` Mach-O file on
private card copies then used the guest BSD `write`, `sync`, `reboot`, `open`
and `read` syscalls directly. No probe binary, modified firmware image or
Apple-derived file was added to the repository or staged on the phone.

The first direct probe wrote start and done markers around `sync` to the
data volume. In the reboot trial, `sync` returned zero and the guest entered
launchd shutdown, printed `MACH Reboot`, then remained running until the
140-second host limit. A later boot removed the marker under
`/private/var/tmp`; that directory is unsuitable for persistence testing.
The corrected probe wrote a 47-byte marker under
`/private/var/mobile/Library/Preferences`, returned zero from `sync` and
called `reboot(0)`. This time XNU aborted during shutdown with a fault at
address `0x20` before `MACH Reboot`; the host stopped QEMU at 80 seconds.
A separate job delayed `reboot(0)` by 45 guest seconds. It again reached
`MACH Reboot`, then emitted six more heartbeats without a platform reset
before the 180-second host limit. An automated QMP reset conditioned on that
marker was prepared for another fresh run, but that run stalled before the
scheduled reboot, so **no QMP reset command was sent**. These outcomes show
a guest-initiated shutdown path, but no reliable, completed platform reset
or clean unmount.

A second QEMU process used the same data partition and an offline-restored
root partition containing a readback job. That *guest* opened the persistent
marker, read 47 bytes and wrote an exact copy to a separate data file.
Both files match the first run's SHA-256
`4f319ed2db04f95950946175d8b4736c254db39fcbddb3a5c985d23f977a5853`.
Read-only full `fsck_hfs -dfn` on the data partition after each run exits 8
only for the existing `HasFolderCount` findings at IDs 32 and 33; no
bitmap or volume-header issue was reported. This establishes guest write,
direct sync call and guest readback across a new QEMU process, while **clean
guest reboot and filesystem acceptance remain open**. The reused input root
already had `nextCatalogID` and attributes-file clump-size findings before
these probes; the earlier untouched source root did not. Thus those header
findings cannot be attributed to the latest syscall probes. The private
`work/native-xnu-qemu-syscall-20260927-001/report.json` keeps the exact run,
file-hash and fsck receipts.

A further control started from the untouched source root with no reported
bitmap or volume-header issue before boot (its legacy folder-count warnings
remain). An immediate reboot still aborted at the **same** instruction,
`_hfs_swap_BTNode+0xcc`: a null B-tree context was dereferenced at offset
`0x20`. The symbolized stack runs through HFS buffered write, vnode fsync,
unmount and the BSD reboot syscall. The failing volume has not been
identified. Thus the reused root's earlier header mismatch is not required
for this shutdown fault; bypassing the null check would hide a filesystem
write problem.

Another fresh-source-root run reached `BOOT_TIME`, returned zero from guest
`sync`, wrote the persistent marker and printed `MACH Reboot` without a
panic. After three more heartbeats, QMP `system_reset` was sent; QEMU's
`-no-reboot` setting made it exit. This was a **host-mediated** reset after a
guest shutdown request, not a completed guest platform reset. A second
QEMU process using its preserved data partition reached `BOOT_TIME` and a
guest read the exact 47-byte marker back; the second root was changed
offline only to install the readback job. The data volume after both runs
still has only its existing folder-count findings. The source root had no
new header finding before the first boot, but after the shutdown attempt
`fsck_hfs -dfn` reported a new `nextCatalogID` and file/directory-count
mismatch, with no bitmap mismatch. The second, host-stopped boot also left
an attributes clump-size mismatch. Since heartbeats continued after `MACH
Reboot`, the guest's unmount cannot be assumed complete. At this stage,
clean root integrity and guest-controlled reboot remained open; the later
watchdog experiment below resolves the QEMU reset path, but not the root
integrity finding.

Run `007` is the reason not to widen phone writes: after a 140-second
unclean QEMU stop with root writes enabled, `fsck_hfs -fn` found new root
bitmap under-allocation and a volume-header repair need, in addition to
older folder-count warnings. This does not yet distinguish an adapter
ordering bug from dirty metadata left by an unclean stop. Next work should
identify the shutdown fault and missing platform reset, trace which mount
receives the root catalog changes, then require a completed guest reboot,
post-reboot file hashes **and** read-only checks of both volumes before
trusting persistence. No additional physical reboot or root-write
enablement is required for that investigation. The later watchdog and data
readback run below completes the guest reset/data-file portion of this
test; root integrity remains open.

The compact [evidence record](../validation/pinephone-power-storage-2026-09-27.json)
lists the executed and unexecuted checks.

## WFI phone measurement and guest watchdog reset

The first of the requested three WFI phone trials used the existing
data-only storage policy and root-write guard. In its 30-minute UART
window, `BOOT_TIME` appeared at 261.569 seconds and 90 twenty-second
heartbeats continued without a panic. The first measured WFI increase was
about 60 seconds after `BOOT_TIME`. Across the post-boot window, the guest
counted 142,434 WFI entries and exits and 30.75 seconds inside WFI, only
2.02% of the 1,520-second interval. During a later 500-second interval,
WFI was flat but timer IRQs rose by 113,353; this is not a lost timer
re-arm. The subsequent live capture showed high WFI residency, and a
one-shot kernel-task snapshot found an idle runnable thread and no other
runnable kernel-task thread. The first window did not trigger its stall
snapshot. At the end of that window the phone was still running; the two
other WFI trials and the spinning baseline remain open.
The private `work/native-xnu-idle-phone-20260927-001/trial1-report.json`
and continuing Omega2 capture retain the measured counters.

The same phone run later reset into Jumpdrive without a readable XNU panic.
The first recovery observation was at 17:24:20 UTC; the exact reset time
and cause are unknown. Recovery battery was 5% at 3.630 V. The full UART
archive has 296 heartbeats after `BOOT_TIME`. Across the last hour, the
guest measured 3,543.07 seconds in WFI out of 3,600 seconds (98.42%),
while timer IRQs rose by 503,941. Thus the final hour does not show a lost
timer re-arm, but the low recovery battery also does not prove a power
saving without a matched spinning-kernel run. Read-only Jumpdrive hashing
confirmed the root partition still matches the pretrial backup. The USB
gadget reported `not attached`; the data partition was therefore copied
read-only over UART in 128 individually checked 4 MiB chunks, and its host
hash matches the phone's direct hash. No further boot or phone-media write
was attempted. The private
`work/native-xnu-wfi-postreset-20260927-001/postreset-report.json` holds
the counters and hashes.

Read-only `fsck_hfs -dfn` on that latest data copy exits 8 with the prior
`HasFolderCount` finding at ID 33 and a **new** `/run` directory-valence
mismatch: 11 catalog children but a stored count of 10. It reports no new
bitmap or volume-header problem. The previous verified data copy also had
the same 11 `/run` children, with a stored count of 11. Between copies,
`/run/utmp` and `/run/utmpx` were recreated (catalog IDs 61/62 became
98/99), but the folder count fell by one. That is a real catalog-metadata
regression, not just the older folder-count feature flag. An interrupted
remove/recreate during the low-battery reset is plausible; these two
snapshots do not prove whether the reset or storage ordering caused it.
On a **disposable host copy only**, `fsck_hfs -dfy` repaired the volume and
a second read-only check exited 0. The repair changed four sectors:
primary and alternate volume headers, one byte for ID 33's folder-count
flag, and one byte restoring `/run` valence to 11. The original phone image
and its UART copy kept their hashes; no repair was staged on hardware.
The private `work/native-xnu-wfi-postreset-20260927-001/catalog-repair-report.json`
and `repair-control-report.json` retain exact offsets, hashes and fsck logs.

The older `HasFolderCount` warning has a different origin from that `/run`
regression. In the current data catalog, ID 33 is the guest-created
`/.Archived_Directories\r` folder, with folder-record flags 0 and an empty
subfolder count. The prepared data image before guest use passed this same
fsck version after its offline setup repair. `HasFolderCount` is bit `0x10`
in each HFSX **folder catalog record**, not a feature bit in the volume
header. This is consistent with the 2007 guest creating a folder without
the flag expected by the later fsck; the stock root image also has many
such legacy warnings. The warning alone does not prove that the data
volume's format must be rebuilt. The new `/run` valence error remains a
separate, concrete metadata inconsistency. The private
`work/native-xnu-wfi-postreset-20260927-001/trace-folder-33.txt` identifies
the folder record.

A minimal A64 WDOG0 model was added to the private QEMU machine, using the
timer-block register layout in the [Allwinner A64 manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
and the [Linux sunxi watchdog driver](https://github.com/torvalds/linux/blob/master/drivers/watchdog/sunxi_wdt.c):
`0x01c20cb4` selects whole-system reset and `0x01c20cb8` enables the
timer. The tracked
[`check_qemu_pinephone_watchdog.py`](../scripts/check_qemu_pinephone_watchdog.py)
synthetic guest test held its configuration-only control for 1.5 seconds,
then saw the enabled watchdog reset QEMU in 0.62 seconds. A private XNU
platform-restart hook then mapped the watchdog through the existing Device
mapper and wrote those registers on `PEHaltRestart(1)`. In a disposable
QEMU run, the guest printed `MACH Reboot` and QEMU exited 0.6 seconds later
under `-no-reboot`, with no QMP reset or kernel abort. That reused card did
not print `BOOT_TIME`; this proves the reset hook on that guest shutdown
path, not a clean filesystem unmount or successful phone reboot. Neither
the private hook nor its firmware-derived images were staged on hardware
or committed. The QEMU model and private
`work/native-xnu-watchdog-20260927-001/boot-reboot2/report.json` hold the
implementation and run evidence.

## Guest watchdog reboot and data-volume persistence

A fresh disposable QEMU card used the prepared direct-sync/reboot guest job
and a data partition with no prior probe marker. The first boot mounted
both volumes, wrote the 47-byte marker to
`/private/var/mobile/Library/Preferences/ahv-direct-reboot.err`, returned
success from guest `sync(2)`, printed `MACH Reboot`, and exited through the
modeled watchdog in 0.6 seconds. QEMU received no QMP reset. Read-only
mounting of the extracted data partition found the exact marker at that
path, SHA-256
`4f319ed2db04f95950946175d8b4736c254db39fcbddb3a5c985d23f977a5853`.
The first boot did not print `BOOT_TIME`; its reboot job ran earlier.

For a second QEMU process, only the disposable card's root partition was
replaced offline with the prepared readback-job image; the data partition
hash was checked unchanged before launch. The guest created
`/private/var/tmp/ahv-readback.err`, which did not exist before that boot,
by reading the persistent preferences file. Its 47 bytes and SHA-256 match
the marker exactly. UART did not reach `BOOT_TIME` within 150 seconds, so
this proves guest readback, not a full second userspace startup. The host
then stopped QEMU. Read-only `fsck_hfs -dfn` on data before boot, after the
watchdog reboot, and after the second host stop exits 8 each time for only
the same `HasFolderCount` flags at folder IDs 32 and 33. No new data
bitmap or volume-header finding appeared.

The first boot's disposable **root-writable** copy acquired new invalid
volume directory-count and `nextCatalogID` findings that were absent in
its preboot fsck. Its bitmap check did not report a new mismatch. Thus the
data write/sync/guest-reboot/guest-readback sequence passes in QEMU, while
clean HFS acceptance still fails on root. The second readback root already
had separate preboot header findings, so its subsequent state is not used
to attribute first-boot root changes. Physical root writes remain blocked;
neither QEMU image nor the private watchdog hook was staged on the phone.

The root discrepancy is now localized. The first QEMU boot added catalog
folders ID 5753 (`/.Archived_Directories`) and ID 5754 (`launchd` under
the root volume's `/private/var/tmp`). Both primary and alternate volume
headers advanced their directory count only from 1214 to 1215 and their
`nextCatalogID` only from 5753 to 5754; fsck expects 1216 and 5755.
On a separate disposable host copy, changing just those two header fields
in both headers removes the **new** fsck findings. The preexisting
`HasFolderCount` findings remain. QEMU used `cache=writethrough`, and the
guest `sync(2)` returned success, but the evidence does not yet show
whether XNU failed to submit its last header update, the storage adapter
lost ordering, or reset occurred before the filesystem completed its
shutdown work. The private
`work/native-xnu-watchdog-integrity-20260927-001/root-header-analysis-report.json`
records the catalog IDs, header values, hashes and control result.

A second disposable QEMU control used the older platform code without the
watchdog restart. It printed `MACH Reboot` and eight more heartbeats during
its 150-second bounded run, with no kernel abort or platform reset. Its
post-run root catalog again contained folders 5753 and 5754, while both
volume headers retained directory count 1215 and `nextCatalogID` 5754;
read-only fsck reported the same two new header findings and no bitmap
finding. The prepared root image had neither header finding beforehand.
This makes the watchdog's short reset delay insufficient as the sole cause
of the mismatch. It does not prove a completed unmount, nor distinguish
an XNU flush omission from an adapter ordering fault. Three shorter
replays and the other 150-second replay did not fault; most never invoked
shutdown. No crashing vnode was available to identify its HFS file ID,
so the proposed attributes-file ID 8 explanation remains unconfirmed.
The private `work/native-xnu-hfs-panic-probe-20260927-001/long-trial-02/root-fsck-report.json`
and UART trace retain that control.

An ordered QEMU SD-card trace of another 150-second root-writable control
reached `MACH Reboot` without a panic. It recorded 2,296 actual block
writes. The catalog sector containing `/.Archived_Directories\r` was
written at trace line 6327. The alternate and primary root headers were
written at 6400/6404 and again at 14664/14668. The catalog sector
containing the new `launchd` folder was written later, at 14716, followed
by CMD13 status and CMD17 readback. **No root-header write followed that
catalog write.** The final root image contains both folders, but the
headers still say directory count 1215 and `nextCatalogID` 5754; fsck
reports the same two new errors. QEMU's block backend therefore did not
silently lose a later header write: no later header write reached the SD
card in this trace. The provider's request queue is FIFO, but this does
not yet identify why XNU did not submit a final header update or whether
its `sync(2)` completed all filesystem metadata work. The data-volume
sector containing the probe's `START`/`OK` marker was written
at trace lines 16106 and 17327, both after the `launchd` catalog sector.
Those disk writes alone do not timestamp the two guest writes and the
intervening `sync(2)` precisely enough to prove syscall ordering. The private
`work/native-xnu-hfs-panic-probe-20260927-001/write-trace-long-01/root-trace-analysis.json`
records the LBAs, write order, final image and fsck evidence.
The private
`work/native-xnu-watchdog-integrity-20260927-001/acceptance-report.json`
and the compact [evidence record](../validation/pinephone-power-storage-2026-09-27.json)
retain the exact run, hash and fsck receipts.

A disposable **data-only** QEMU control then used the root from that first
writable boot, with only its two stale header fields corrected offline in
both headers. The data volume was preserved from the successful guest
write/sync/reboot run. It mounted both volumes, but the root-write guard
still rejected six single-sector writes at global LBAs 2048, 6744, 10840,
6768, 6752, and 10248. The guest printed `MACH Reboot` at 15.8 seconds,
then `sync failed reason=1` and continued heartbeat output until the
180-second host stop. It did not print `BOOT_TIME`; this control is not a
successful normal boot. Pre-creating those two directories and fixing the
header counts is therefore insufficient to eliminate root writes or make
the current data-only sync path clean. No physical image was changed.
The private `work/native-xnu-prepared-root-20260927-001/boot-data-only/report.json`
and UART retain the exact result.

The locally pinned IOStorageFamily 1.5.2 source
(`vendor/iostoragefamily-1_5_2/IOGUIDPartitionScheme.cpp`, retrieved by the
[external source procedure](../integrations/README.md))
shows the partition driver passing the whole medium's `isWritable()` value
into every GPT child's `IOMedia::init`.
The native adapter must advertise whole-medium write capability to mount
the data partition read-write, so its root child is advertised writable
too. This explains why the provider's bounded root-write guard sees root
metadata requests, although it does not establish why HFS submits them
after the root mount reports read-only. A matched QEMU control changed only
the storage binding's `writes_enabled` value from 1 to 0 while preserving
the same adapter object and initial root/data images. It reached the HFS
checks, logged four `disk0s1: device is write locked.` lines instead of
provider `unsupported function` failures, mounted root read-only, and
failed to mount `/private/var` (`mount_hfs: Permission denied`). It did not
reach `BOOT_TIME`. The root write attempts therefore persist even when
the entire medium is advertised write-protected; whole-medium protection
also prevents the needed data mount. The first attempted control used an
obsolete module that failed MMC initialization, so only the rebuilt
single-binding-change control supports this comparison. A partition-level
read-only advertisement or a fix to the HFS root write path needs a
separate QEMU test. The private
`work/native-xnu-prepared-root-20260927-001/boot-whole-readonly-v2/report.json`
and `work/native-xnu-whole-readonly-control-20260927-001/build-report.json`
retain the receipts. Physical root writes remain blocked.

A QEMU-only partition probe now gives the root child a read-only
`IOMedia::init` writable argument when the GPT partition ID is 1, leaving
partition 2 writable. The first private branch changed the adjacent media
*attributes* argument and had no effect; a runtime counter confirmed that
branch executed for all three GPT children. The corrected branch targets
the separate writable argument. With it, root metadata attempts return
`disk0s1: device is write locked.` at the root media layer, and none reach
the provider's bounded write guard. The data volume still mounts read-write.
This is an XNU/IOStorageFamily compatibility probe, not a phone-staged
kernel or a change to the physical root-write policy.

The strongest disposable QEMU pair started with a marker-free data image
whose read-only fsck reported only the existing `HasFolderCount` flags at
IDs 32 and 33. Its first guest wrote a 47-byte marker to the data volume:
the `OK` line is emitted only after the direct `sync(2)` call returns zero.
It printed `MACH Reboot` and exited through the guest watchdog at 19.8
seconds, with no QMP reset. The root partition's SHA-256 was exactly
unchanged; the data partition changed and contained the complete marker.
Data fsck still exited 8, but reported **only the same two folder flags**,
with no new bitmap, header, or catalog issue. A fresh QEMU process kept
that data partition and used an offline readback-job root. It reached
`BOOT_TIME` at 15.3 seconds and wrote a 47-byte readback file; the original
marker, marker after reboot, and guest readback have the same SHA-256,
`4f319ed2db04f95950946175d8b4736c254db39fcbddb3a5c985d23f977a5853`.
The readback root also remained byte-for-byte unchanged, and data fsck
again had only IDs 32 and 33. The second process was host-stopped at 50
seconds after the readback, so it does not prove a second clean shutdown.
This passes the QEMU data write/sync/guest-reboot/fresh-readback check with
root writes disabled, while full fsck exit-zero acceptance remains open
because of the pre-existing folder flags. The private
`work/native-xnu-partition-ro-watchdog-20260927-001/` reports, images,
UART, fsck logs, and readback bytes retain the evidence.

This pair used the known progressing QEMU kernel's idle path plus the
previously tested watchdog restart hook. The full WFI diagnostic kernel
stalled after mounting both volumes on one fresh-data run; replacing its
WFI site with the older spinning instruction did not fix that run. A
separate readback run with the full diagnostic timer later faulted with its
PC inside a diagnostic heartbeat string after writing only a 64-byte
prefix, so it is not used for
the clean pair above. These are QEMU timing/build differences to resolve
before moving the partition probe to the phone. Physical root writes have
never been enabled for these trials.

A follow-up removed the two pre-existing data-volume fsck warnings on an
**offline, disposable data copy**. `fsck_hfs -dfy` changed only data-volume
sectors 2, 98384 and 1048574; the catalog-sector changes set the two
`HasFolderCount` flags. Read-only `fsck_hfs -dfn` then exited 0. No root
image, phone partition or backup was repaired. The same QEMU partition-level
root read-only patch and data-only storage guard booted this repaired input.
The first guest wrote the exact 47-byte `START`/`OK` marker, returned zero
from `sync(2)`, and reset via the guest watchdog without QMP at 15.5 seconds.
The root hash remained unchanged, and data fsck exited 0 after the reset.

A fresh QEMU process then used that data with the readback-job root. It
created a 47-byte readback file whose bytes exactly match both the persisted
marker and the original guest output. Its root hash remained unchanged, and
data fsck again exited 0, including the bitmap, catalog and volume-header
checks. This second run did **not** print `BOOT_TIME` during its 50-second
window, although it mounted both volumes and completed the readback job; the
prior pair reached `BOOT_TIME` with the same readback root and an unrepaired
data input. The clean-data pair therefore proves QEMU data write, sync,
guest reboot and fresh-process readback with fsck exit 0, but not a reliable
second normal boot or physical durability. The private
`work/native-xnu-data-clean-20260927-001/acceptance-report.json`, fsck logs,
UART, exact file bytes and partition hashes retain the evidence.

A repeat of that clean-data readback boot also missed `BOOT_TIME` over 75
seconds, but its 20-second heartbeat kept advancing. It again created the
exact 47-byte readback file, and post-stop data fsck exited 0. A bounded
QMP snapshot at 35 seconds found 33 kernel-task threads, including an idle
thread, one running thread and an active timer wait; it did not identify
the delaying user process. This is a live, incomplete userspace startup,
not evidence that WFI or the timer IRQ stopped. The private
`work/native-xnu-data-clean-20260927-001/readback-repeat/` report, UART and
thread snapshot retain this control.

Matched readback controls clarify the limit. The earlier unrepaired data
image, with the same readback root and kernel, reached `BOOT_TIME` at 16.43
seconds; its data fsck still reported only the two pre-existing folder flags.
A fresh clone of the **repaired** data, started with the same command and
read-only QMP PC sampling, reached `BOOT_TIME` at 16.83 seconds. Its guest
readback was exact, both root hashes remained unchanged, and data fsck
again exited 0. Thus repairing those flags does not deterministically
prevent `BOOT_TIME`. The two clean-data runs that missed it and the sampled
run that reached it are consistent with a timing-sensitive startup path;
QMP observation itself may perturb timing, so this does not identify the
race or establish reliable boot. The private
`work/native-xnu-readback-control-20260927-001/boot/report.json` and
`work/native-xnu-data-clean-20260927-001/readback-pc/report.json` retain
the matched UART and PC samples.

A further repeat from the **host-stopped** readback card failed at a more
specific boundary. At 35 seconds, a read-only QMP process snapshot still
listed `fsck_hfs`; by 65 seconds it had exited. The UART then printed
`mount_hfs: Invalid argument` for `/private/var`, launchctl's mount-tool
error and `MACH Reboot`, with no `BOOT_TIME`. A second clone of the same card
failed the same way. Its data partition remained byte-for-byte unchanged in
the first failed run, and full read-only host `fsck_hfs -dfn` exited 0 on
both the input and output. Its primary HFS volume-header attributes were
`0x80000000`, with the clean-unmount bit clear.

On a disposable copy, host `fsck_hfs -dfy` changed only data-volume sector
2, setting that bit and changing the last-mounted marker from `10.0` to
`fsck`. That control mounted `/private/var` and reached `BOOT_TIME` at 54.29
seconds. More narrowly, a clone changing **only the clean-unmount bit**
mounted data and reached `BOOT_TIME` at 54.59 seconds; a clone changing
**only the last-mounted marker** still failed the data mount and missed
`BOOT_TIME`. The root partition hash remained unchanged in every run, and
full read-only data fsck exited 0 after both one-field controls. The guest
cleared the clean bit again during the successful run, which was then
stopped by the host without a guest unmount. For this exact post-readback
image, the dirty primary header explains the later repeat-boot mount
failure; `fsck -n` exit 0 alone did not predict whether this older guest
would mount it. It does **not** explain the earlier readback runs that
mounted data but still missed `BOOT_TIME`. These controls did not touch
the phone. The private
`work/native-xnu-readback-process-20260927-001/analysis-report.json`,
process snapshots and fsck logs retain the comparisons.

To test a clean exit after guest readback, a disposable QEMU root copy got a
small readback job that checks the persisted 47-byte marker, calls `sync`,
checks its return value, then calls `reboot(0)`. Only one root sector changed
offline to install it; the guest kept root read-only. With the earlier kernel
that lacked the watchdog hook, the job printed `MACH Reboot` but QEMU did not
reset within 90 seconds. The data volume nevertheless had its clean-unmount
bit set and passed full read-only fsck.

The same job on a fresh card with the watchdog-enabled kernel caused QEMU to
exit on the guest's request after 51.01 seconds, without a QMP or host reset.
The data header retained its clean-unmount bit (`0x80000100`), full read-only
fsck exited 0, and both the original marker and guest readback contained the
same 47 bytes (SHA-256
`4f319ed2db04f95950946175d8b4736c254db39fcbddb3a5c985d23f977a5853`).
The root partition hash did not change during the guest run. A third fresh
QEMU process, using that card's data and the original readback root, mounted
data and reached `BOOT_TIME` at 77.83 seconds. Its root also stayed unchanged
and data fsck exited 0. That third process was stopped by the host at 90
seconds, leaving the data clean-unmount bit clear again (`0x80000000`). Thus
guest sync/readback/watchdog reboot produced a clean HFS volume that booted
again; a host stop still leaves the older guest's next mount vulnerable to
the dirty-header failure above. These runs touched no physical phone media.
The private `work/native-xnu-readback-clean-reboot-20260927-001/analysis-report.json`,
UART, per-run reports and fsck logs retain the evidence.

An attempted full `fsck_hfs -dfy` repair on a separate regular-file copy
of another postboot root image **failed**. The Linux fsck expanded the
573,416-sector image to 573,440 sectors, then treated sector 573438 as the alternate
volume header instead of the image's actual sector 573414. Repair and
read-only verification both exited 8 with an invalid alternate header.
The source hash did not change, and this failed output was not booted or
staged on the phone. Offline repair of this non-32-sector-aligned root
image needs a correctly bounded block device or a tool fix before it can
be considered safe. The private
`work/native-xnu-prepared-root-20260927-001/repair-report.json` and fsck
logs retain that failed control.

## Host USB route retired

The host USB power helper and its passwordless sudo rule were removed at the
user's request. The Jumpdrive-specific `UDISKS_IGNORE` rule was also removed,
restoring the host's normal policy on fresh USB enumeration. The
already-enumerated partitions retained the old cached ignore flag until the
user reconnected USB. On the fresh enumeration, Jumpdrive appeared as
`1209:4201`; UDisks reported `HintIgnore=false` for both HFS volumes, the
eMMC boot volume and the microSD volume, and all four auto-mounted under
`/run/media/<user>/`. None of these host changes altered the Jumpdrive image
on the phone.

One controlled ten-second hub-power cycle while Jumpdrive was enumerated
caused the USB link to disconnect and re-enumerate, but did not establish a
battery-powered phone reset. The later move to another USB port enumerated
Jumpdrive as `1209:4201` and exposed its eMMC and microSD LUNs. Intermittent
USB disconnects were visible in the host kernel log; the cause was not
established. The watchdog restart path is still needed for unattended return
from XNU to Jumpdrive.

## 28 September physical control and 24 MHz candidate

The validated WFI/watchdog/data-only bundle ran on the phone for 29 minutes
51 seconds before the user manually restarted it into Jumpdrive. It reached
`BOOT_TIME` at 423.7 seconds and emitted 89 heartbeats without a kernel panic
or a storage sync failure. Root writes were refused (`disk0s1: device is write
locked.`), and the root partition retained its preboot SHA-256
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Guest WFI residency after `BOOT_TIME` was only about 0.5% of heartbeat
counter time. The first post-`BOOT_TIME` idle/WFI increase was about 40
seconds later; timer IRQs continued. The battery read 45% before boot and
33% after the half-hour run while powered by the current USB connection.
Because the reset was manual and UART contained no `MACH Reboot`, the A64
watchdog hook remains **unverified on hardware**. The private
`work/native-xnu-physical-validated-bundle-20260927-001/` UART,
`uart-analysis.json`, `postrun-report.json`, full 512 MiB data copy and
`var-after.tar` retain the evidence. The archive includes the entire data
volume; `/private/var/logs` and `vm` were absent. The optional offline
reconstruction of missing `/private/var` entries was not attempted.

Read-only `fsck_hfs -dfn` on the post-run data copy exited 0, but its primary
HFS volume header had the clean-unmount bit clear. On a backed-up clone,
`fsck_hfs -dfy` changed only sector 2: the clean bit and four bytes of the
last-mounted marker. That exact sector was written to the Jumpdrive data
partition only after verifying its full source hash and preserving the old
sector; the full 512 MiB remote readback matched the repaired clone SHA-256
`557ac3a1b7e1ce36055651fddf4493d98b489787c6f10b03811360323db80f97`.
The root was not written. The private
`work/native-xnu-data-clean-20260928-001/receipt.json` records the repair.
This is a required preboot step after an unclean manual reset, even when
read-only fsck reports no structural error.

The next original storage candidate changes MMC2 from the 400 kHz
identification clock to the 24 MHz OSC24M parent after `EXT_CSD` discovery.
It keeps 1-bit legacy signaling, the already-programmed A64 sample-delay
bit, the internal CLKCR divider at zero, and uses only host clock-update
operations; it does not issue a card-mode command. Controller errors or
timeouts trigger a one-time 400 kHz downgrade and card re-identification;
reads may retry once, while an uncertain write is reported as failed rather
than replayed. The heartbeat now prints the interrupted PC/LR and a
validated current PID, or `ffffffff` when unavailable. The root partition
remains advertised read-only and physical root writes remain blocked.

The synthetic QEMU MMC2 check read sector 17 with identical SHA-256
`8e6d10d6c91dba67b2876ec3c81ffd7ff76ad09ccabf8cf79cb41d879b0ed226`
at 400 kHz and 24 MHz. A full 400 kHz control with identical backed-up
root and repaired data reached `BOOT_TIME` at 18.02 seconds. An initial
24 MHz run mounted both volumes but missed `BOOT_TIME` in 94 seconds; it
logged neither CRC/timeout fallback nor panic. A subsequent exact-candidate
run reached `BOOT_TIME` at 14.26 seconds, with the fast-clock marker and no
fallback. Root hash remained unchanged in both runs. The first miss limits
this to a successful QEMU gate on one run, not repeatable startup. The
private `work/native-xnu-fastclock-20260928-002/` reports, UART and QTest
record both outcomes. The candidate's kernel, timer and fixed-size storage
images have been staged on AHVBOOT with full hash verification and exact
rollback copies.

The QEMU boot-time difference does **not** measure a 60-fold storage-speed
gain. In this PinePhone machine, the MMC2 CCU clock register is readable and
writable state, while the model explicitly implements only the AHB bus gate
and reset for controller visibility; it does not apply the programmed card
clock to transfer timing. The 24 MHz QEMU runs verify clock programming,
sector contents and continued guest execution. The physical timing below
provides the boot-time comparison.

Immediately before the physical trial, Jumpdrive read-only
preflight rechecked both full eMMC partition hashes, every staged boot file
and rollback copy, and the repaired 512 MiB data backup. The data backup
passed `fsck_hfs -dfn` with exit 0 and “appears to be OK.” A second full-hash
preflight read the HFS volume attributes as `0x80000900`, with the clean-unmount
bit set. Battery read 35% at 3.767 V, charging over USB. The one-shot microSD
selector remained `D`
(recovery), and no XNU boot was triggered. The private preflight receipt,
bounded UART capture/monitor, post-run copy and heartbeat symbolizer are in
`work/native-xnu-fastclock-20260928-002/`. A QEMU heartbeat PC at
`0xc06c2194` resolves to the A53 cache-maintenance hook's return path; that
single sample does not identify the post-`BOOT_TIME` busy thread. A private index of 196
Mach-O images from the stock root volume can resolve uniquely mapped user
addresses without a guest shell; executable addresses shared across many
images still require a PID-to-path or loaded-image mapping.

The first physical 24 MHz trial started at 04:13:11 UTC, after a Jumpdrive
shell command sent too early at 04:09 did not reboot the phone. `BOOT_TIME`
arrived about **25.4 seconds** after the actual reboot command, versus
**423.7 seconds** for the recent 400 kHz physical control on the same root
and repaired data layout, a **16.7×** observed boot-time improvement. The
UART confirmed `one-bit data clock=24000000 Hz`; there was no clock fallback,
storage CRC/timeout message or panic. The phone emitted 34 twenty-second
heartbeats until the user manually reset it after about 11 minutes. Across
the post-boot intervals, WFI ticks occupied about 90.0% of nominal elapsed
counter time, and 98.4% across the last ten intervals. Timer IRQs advanced
to 103,219. This is guest-counter evidence of a sustained idle path, not a
host-CPU estimate.

The busy stretch after `BOOT_TIME` still lasted roughly 40–60 seconds. Its
sampled PCs belonged to the MMC2 `issue` path once and the A53 cache-clean
hook twice, all under PID 0 (`kernel_task`); 30 later samples resolved to
`machine_idle`. Those sparse samples do not identify a user daemon or prove
that the busy window shrank. The one-shot thread snapshot printed during a
quiet period, but subsequent heartbeats and WFI progress show no sustained
stall. No guest `MACH Reboot` occurred, so the physical WDOG0 restart hook
remains untested. The battery changed from 35% / 3.768 V before the boot to
29% / 3.744 V after the run and recovery while on USB; the readings include
Jumpdrive time, and percentage is too coarse to attribute the drain to a
single component.

Jumpdrive post-run readback found the root SHA-256 unchanged at
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The full 512 MiB data copy matched the phone's hash
`cf564834da74c1094b05142a97face401a37d9c968e39d9c4410ae36c23378b8`
before and after transfer, and read-only `fsck_hfs -dfn` exited 0. The manual
reset left its clean-unmount bit clear. On a clone of that full backup,
`fsck_hfs -dfy` changed only HFS volume-header sector 2. That exact sector
was written after unmounting the host view; a full Jumpdrive readback matched
the repaired clone hash
`fab1e11c07704d12cedbaeb3c925f738f913bfd9f3854aee80a4e81ddfe31e57`.
The root remained unchanged. The archived data volume still lacks
`/private/var/logs` and `vm`; `/Library/Logs` on the stock root is a symlink
to `/private/var/logs`, and the stock BTServer launch job targets
`/var/logs/BTServer/{stdout,stderr}`. The host-mounted tar archive remaps
owners to uid/gid 1000, so the raw HFS image is the authoritative ownership
backup. The user has prioritized a timed clean reboot and headless backlight
test before adding those log directories to the phone.

## One-shot clean reboot on the phone

A hash-pinned timer/storage pair now schedules a delayed XNU thread call
after MMC bootstrap. The default is 720 seconds; the callback calls the
BSD `boot(RB_BOOT, 0, NULL)` path from thread context. XNU then flushes and
unmounts before the existing A64 WDOG0 `machine_restart` hook. A 30-second
QEMU gate reached `BOOT_TIME`, fired the callback, printed `MACH Reboot`, and
exited on its own with a clean data volume, read-only fsck exit 0, and an
unchanged root partition. The builder permits a 30–3600-second delay and
refuses source images outside the pinned physical bundle.

On 2026-09-28, a 720-second physical run reached `BOOT_TIME`, kept its
20-second heartbeats, fired `AppleHV: clean reboot thread call fired` and
printed `MACH Reboot`. The UART then showed BL31, U-Boot's one-shot selector,
`AppleHV starting Jumpdrive`, and the Jumpdrive shell. This is the first
physical WDOG0 restart result; no manual reset was used. The host did not
immediately see the Jumpdrive USB gadget after the warm restart. Its MUSB
controller reported `b_idle` and `not attached` despite USB power being
online. A temporary runtime write of `peripheral` to the MUSB `mode` sysfs
attribute restored ordinary USB enumeration; no boot image, host USB route,
or persistent rule was changed. The observation monitor timed out waiting
for USB even though UART had already proved the return to Jumpdrive.

Before USB enumeration, the Jumpdrive serial shell read the data volume's
primary HFS attributes as `0x80000900`, with the clean-unmount bit set, and
reconfirmed the root SHA-256
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
It also read the data partition SHA-256
`bd483949dd4007fcf8245c54d6a32cef88d8821dbd1cf07366f64bf14fb20647`.
On USB enumeration, the host automounter briefly mounted the clean data
volume read-write. It was unmounted promptly and remounted read-only for the
post-run copy. The host's mount/unmount changed the volume hash and primary
attributes (`0x80000100` afterward), so the later fsck is not a test of an
untouched, immediately post-XNU image. The full 512 MiB copy matched the
post-host-mount phone SHA-256
`4261f75a62ee9c62a7307aeca57ac237addb25361083250e5124a6df257cf848`;
read-only `fsck_hfs -dfn` exited 0 without repair, and the root remained
unchanged. The serial clean-bit reading before host access supports clean
guest unmount independently of that limitation.

The pre-stage battery reading was 31% while USB charging; shortly after the
run it was 24% and later recovered to 26%. Those timestamps include time in
Jumpdrive and a delayed initial reboot command, so this is not a matched
12-minute drain estimate. Jumpdrive reported USB input online with a 500 mA
input-current limit and 1.5 A `current_max`. A temporary 900 mA Jumpdrive
limit was verified during recovery charging; the comparison boot restored
500 mA first. The later XNU PMIC probe is described below.

The optional headless variant schedules a separate 45-second callback after
the logo interval. It checks PH10's output mode, then clears only the
`LCD-BL-EN` latch through the storage module's already Device-mapped PIO
accessors. The first QEMU attempt exposed an off-by-four PH configuration
register address and was rejected after a guest abort. With the corrected
address, QEMU reached `BOOT_TIME`, cleared a pre-seeded PH10 latch, logged
`headless backlight off PH10`, then completed the clean reboot with fsck 0
and an unchanged root. The QEMU run
pre-seeded PH10 because direct QEMU kernel loading does not execute the
PinePhone logo bootloader's GPIO setup. [Structured evidence](../validation/pinephone-timed-reboot-2026-09-28.json)
records the gates and the post-run limitation.

The physical headless run started at 06:50:04 UTC with the battery at 31%,
3.824 V, charging, and the Jumpdrive input-current limit restored to 500 mA.
The separate backlight callback fired around its 45-second deadline. Two
UART capture processes briefly read the same Omega2 serial stream, splitting
the printed `headless backlight off PH10` line between files and losing the
exact `BOOT_TIME` line in this run. This is weaker evidence than an intact
marker, although the QEMU callback independently checked the PH10 latch.
After 32 captured heartbeats, the 720-second reboot callback fired, XNU
printed `MACH Reboot`, and U-Boot returned to Jumpdrive without a manual
reset or observed panic. The monitor saw the recovery shell at 720 seconds
after the USB disconnect. The duplicate capture was then stopped.

The immediate recovery reading was 24%, 3.724 V, charging: a seven-point
drop in about 12 minutes on the same 500 mA USB source. Before the host
accessed the card, Jumpdrive reported the data clean-unmount bit set and
the root SHA-256 unchanged. MUSB again needed a *runtime* switch to
`peripheral` for the USB gadget to enumerate. The host then briefly
automounted data read-write, so the subsequent full 512 MiB copy and fsck
apply to the post-host-mount image. That copy matched the phone's SHA-256
`d3eef6a5ab746d1605aa13f26046b9d7165c7c6dbd8487ee42f8b58babcfb2a7`;
read-only `fsck_hfs -dfn` exited 0, and no repair was required. The archived
`/private/var` had `log`, `db`, `run` and mobile preferences, but lacked
`logs`, `logs/CrashReporter` and `vm`.

The previous lit-screen clean-reboot run also started at 31% and ended at
24%, but its pre-stage reading preceded a delayed trigger and included
additional Jumpdrive time. It was **not a matched observation window**.
The high drain at 98%-class WFI residency makes USB input and PMIC charging
behavior the next power diagnostic. Jumpdrive reports 500 mA before and
after the XNU run; it does not measure the AXP803 state *during* XNU.
The AXP803's own [datasheet](https://linux-sunxi.org/images/f/f4/AXP803_Datasheet_V1.0.pdf)
describes BC detection and a 500 mA limit for a standard downstream USB
port. The bounded, read-only RSB probe below checks the PMIC during XNU.

A second **lit-screen** physical control used the same 720-second clean
reboot, 24 MHz MMC, 500 mA USB input limit, and observation procedure. It
started at 33% / 3.759 V after Jumpdrive recharge; the headless run had
started at 31% / 3.824 V. Lit `BOOT_TIME` arrived 16 seconds after USB
disconnect, and 37 heartbeats continued until the reboot thread callback
at 716 seconds. `MACH Reboot` and the automatic Jumpdrive return followed,
with no panic. Before the host exposed storage, Jumpdrive measured 21% /
3.713 V, still charging at 500 mA, and showed the data clean-unmount bit
set and the root hash unchanged. Thus the two approximately 12-minute
windows lost **12 and 7 reported percentage points**, lit and headless
respectively. The unequal starting charge and voltage, gauge granularity,
and lack of XNU-side PMIC measurements make this a directional result,
not a calibrated power saving. It supports keeping PH10 off for headless
runs. The lit control's complete data copy after the host's brief read-write
automount matched SHA-256
`a0d3028693d087291385f2ba74caf309b8c0217e3360613400548f08b193d067`,
and read-only fsck exited 0 without repair. Before host access its SHA-256
was `015f472ef505e743c05c45342778b29ec31602d80c5ea276e45cb64b7d3b4b55`.
The previous headless timer was restored byte-for-byte on AHVBOOT, with
the one-shot selector at `D`.

## Crash-log paths on the data volume

The full post-headless data backup was cloned before any image edit. The
offline builder in
[`scripts/prepare_pinephone_xnu_log_directories.py`](../scripts/prepare_pinephone_xnu_log_directories.py)
adds `/private/var/logs` and `logs/CrashReporter` as root:root 0755 and
`logs/BTServer` as mobile:mobile (501:501) 0755. It checks the source
SHA-256 and clean bit, creates only a regular-file clone, verifies HFS
ownership/modes and requires read-only fsck exit 0. The staged clone SHA-256
was `b9c81621e09c61f4d7fd8a13fc5b90537bb5f52ed56fcd4e945cf1a2643d66f1`.
On a disposable QEMU card with the clean-reboot module, `/private/var`
mounted, the two previous BTServer missing-path messages and the
crashreporterd log-directory message did not appear, and the guest rebooted
with an unchanged root and fsck 0. That short QEMU run did **not** emit
`BOOT_TIME` before the scheduled reboot, so it does not establish a complete
userspace boot with the new layout. The later lit-screen physical control
*did* reach `BOOT_TIME` with this layout. Its UART had no missing log-path
message; `/private/var/logs/BTServer/stderr` contains BTServer's ordinary
"No bluetooth on this device" result, and
`/private/var/logs/AppleSupport/general.log` was created. The
`CrashReporter` directory was present but empty at readback.

With Jumpdrive's host view of partition 2 unmounted, only that data
partition was replaced over the recovery network. Full readback from the
phone matched the staged clone SHA-256; the root still matched
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The untouched 512 MiB post-headless image remains the exact rollback. The
physical control boot and clean post-run fsck confirm that these
directories survive and accept daemon writes. `vm` was not created because
this small change targets the observed log errors; a fuller stock-layout
restore remains separate.

## XNU charging-state probe

The optional `--pmic-read` build reuses the 45-second headless thread call to
read six AXP803 registers through the A64 RSB controller. It writes no PMIC
registers. It checks that RSB is clocked and released from reset, uses bounded
transactions, and arms the already-mapped WDOG0 as a 16-second failsafe while
the probe runs. The ordinary timed-reboot build omits this probe. A seeded RSB
QEMU gate reached `BOOT_TIME`, printed the modeled chip ID, and rebooted with
clean data/fsck 0 and an unchanged root. A gated-RSB control skipped the
transactions and also rebooted cleanly. The latter run did not print
`BOOT_TIME` before its short reboot deadline, so it only validates the skip
path and shutdown.

The two-minute phone trial started at 41% / 3.857 V with Jumpdrive's USB
input limit restored to 500 mA. The headless callback read `03=51` (AXP803),
`00=a3`, `01=30`, `2f=10`, `30=01`, and `35=18` under XNU. The
[AXP803 datasheet](https://linux-sunxi.org/images/f/f4/AXP803_Datasheet_V1.0.pdf)
defines `35[7:4]=1` as a 500 mA VBUS limit, `01[6]=0` as *not charging*,
and `00[6]` and `00[4]` as ACIN/VBUS usable indications. Both usable bits
were clear at that instant, although ACIN and VBUS presence bits were set.
`2f=10` is not one of the documented SDP/CDP/DCP detection results. This is
an instantaneous power-path observation, not a current or voltage waveform;
it does not distinguish USB-source droop, charger control, or a transient
during the read sequence. In Jumpdrive after reboot, the corresponding
registers were `00=fb`, `01=70`, `03=51`, `2f=30`, `30=01`, `35=18` and
Linux reported `Charging`: the usable-input and charging bits had returned.
The `00[2]` battery-current-direction indication was clear in both samples,
so it cannot by itself explain the contrast.

The trial's scheduled BSD callback printed at about 116 seconds, followed
by `MACH Reboot` and automatic Jumpdrive return around 122 seconds, without
a panic. Before the host exposed storage, the data HFS clean bit was set and
the root SHA-256 still matched
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
After a brief host automount and clean unmount, the full 512 MiB data copy
matched the phone's SHA-256
`8f2ad0a6036f99e06d6fc3f52283a9d3c199212565119f8599a6954cd02f436a`;
read-only fsck exited 0 without repair. The exact proven 720-second headless
timer was restored byte-for-byte on AHVBOOT, with the one-shot selector at
`D`. The next power experiment should sample charger-enable, USB voltage,
and these status registers repeatedly during XNU under a known USB source
before changing the PMIC's input limit or charger settings.

## Guarded current-limit trial, 2026-09-28

The new `--pmic-limit` build adds thread-context RSB read/write support to the
pinned timer image. It checks the AXP803 ID and BC detection before changing
only `REG35[7:4]`: 1500 mA for a detected CDP/DCP, 900 mA for a
SuperSpeed SDP, and no change for a USB2 SDP or unknown result. An
acknowledged write must read back exactly; a failed 1500 mA write or a later
sample without usable VBUS/active charging selects 900 mA. The ordinary
read-only and no-PMIC builds are unaffected. This policy follows the
[AXP803 register definitions](https://linux-sunxi.org/images/f/f4/AXP803_Datasheet_V1.0.pdf),
but it cannot establish the capability of an unclassified physical USB port.

The opt-in QEMU CDP register model passed secure and nonsecure readback and
invalid-write controls. The original XNU client reached `BOOT_TIME` at
25.72 s, read back 1500 mA, fell back to 900 mA on its synthetic
noncharging status, and rebooted through BSD/WDOG0 after 120 s. Its data
copy passed fsck and the root hash was unchanged. The model reports register
state only; it cannot simulate analog charging.

The 12-minute headless phone run started from a fsck-clean 512 MiB data copy
at 41% / 3.785 V, charging in Jumpdrive at 500 mA. It reached `BOOT_TIME`,
turned off PH10 after the logo, printed continuous idle/WFI heartbeats, and
returned automatically to Jumpdrive through the clean-reboot thread call and
WDOG0. At 5, 45 and 600 s under XNU, the PMIC consistently read `00=a3`
(VBUS present but unusable), `01=30` (not charging), `2f=10` (unclassified
BC result), `33=c5` (charger enabled), and `35=18` (500 mA). The guard
correctly made no current-limit write. Thus the requested charging-bit
acceptance **failed** on this USB source. The immediate Jumpdrive reading
was 37% / 3.774 V and `Charging` at 500 mA. The battery fell four points
over the bounded trial; the two readings span the boot/recovery interval, not
an instrumented battery-current measurement.

Before the host attached USB storage, a UART read showed the data volume's
clean-unmount bit set and the root SHA-256 unchanged. After normal host
automount and unmount, a full read-only copy of the data partition failed
`fsck_hfs -dfn` with a catalog B-tree node offset `0xF00D` (exit 7).
The pre-run image passed the same fsck (exit 0). Because the host mounted
the device between the first UART hash and the copy, this run cannot
attribute the damage uniquely to XNU or the host HFS mount. Clean unmount
did not imply catalog correctness. The failing 512 MiB image and UART log
remain under ignored `work/native-xnu-pmic-limit-20260928-001/`. The exact
pre-run, fsck-clean image was restored to *data partition 2 only*; phone-side
SHA-256 verified the restore and the root hash again matched. The timer was
restored to its exact prior hash and the one-shot selector returned to `D`.
The data partition is mounted read-only on the host for inspection.

The charging question remains open. A prior Jumpdrive recovery briefly used
900 mA on this same port, but the XNU trial neither classified this port as
900 mA capable nor observed usable VBUS. A port-specific 900 mA XNU test
would need a bounded run with readback and fallback; 1500 mA remains gated
on a CDP/DCP detection or a separately verified power source. A future
filesystem capture should acquire the data image *before* USB mass-storage
automount to distinguish guest writes from host mount effects.

## Queue backpressure and catalog integrity, 2026-09-28

The two 12-minute phone runs that produced catalog damage both logged
`AppleHV MMC: queue full` followed by IOKit's `executeRequest: request failed
to start!`. The fsck-clean phone runs logged neither. The wall-charger run's
full data copy, taken through Jumpdrive UART before USB mass-storage attach,
already had catalog node 4's free-space offset stored as `0xF00D` instead of
`0x0DF0`. This rules out the host automount as the cause of that instance.
It does not, by itself, prove the exact HFS byte-swap sequence that turned a
rejected write into that value.

The nub had advertised only 512 bytes for maximum transfer, causing IOKit to
split requests into one-sector operations although the transfer layer accepts
128 sectors (64 KiB). It returned an I/O error immediately when its 128-entry
queue filled. The revised nub advertises 64 KiB and waits without a timeout
for a queue slot in normal thread context. A submission made re-entrantly by
the worker during a completion callback uses a newly allocated FIFO overflow
node; the worker drains fixed-queue entries and then overflow nodes before
idling. It never performs the re-entrant transfer inline. Overflow use is
logged with a cumulative count and pending depth. Allocation failure panics
instead of reporting a recoverable I/O error for backpressure. The reboot
hook also drains accepted writes and requires CMD13 transfer-ready after the
last card write before it arms WDOG0.

The exact new storage module fits below the separate root-read-only stub at
`0xc0685e80`, with `module_end=0xc0685e7c`. A disposable QEMU run of the
paired timer and storage module reached `BOOT_TIME` at 71 s, fired the BSD
reboot call at 91 s, printed `MACH Reboot` at 94 s, left the data clean bit
set, passed read-only fsck (exit 0), and kept the root hash unchanged. It
logged no queue wait, overflow use, failed request start, or transfer error.
An earlier QEMU attempt with the same files stopped making userspace progress
after mounting both volumes; its forced stop left the data clean bit clear
but fsck still exited 0. That run does not validate shutdown and reflects
the previously observed QEMU timing variability. Physical acceptance needs
two consecutive 12-minute boots with clean fsck, unchanged root, and zero
failed starts or error completions.

The first 12-minute phone observation exposed a separate integration error.
It reached `BOOT_TIME` in about 20 seconds, maintained 37 heartbeat lines,
and logged zero queue waits, overflow uses, failed starts, or MMC error
completions. The timed BSD reboot reached `MACH Reboot`, then took an
undefined-instruction exception at `0xc06802c0`, the storage-drain entry.
The private restart hook passed that even address to `BLX`; the storage
function is Thumb and requires `0xc06802c1`. The phone remained in the
kernel debugger and did not return to Jumpdrive. This run **does not count**
toward the two-run acceptance test. After a manual reset, a full Jumpdrive
UART copy made before USB host attach showed the data clean bit set, fsck
exit 0 and the unchanged root hash; battery was 31% and 3.754 V, charging
in Jumpdrive. The QEMU run above printed `MACH Reboot` but
had not actually demonstrated a watchdog reset; treating that marker alone
as success was incorrect. The paired timer builder now rejects a restart
hook unless its drain target exactly matches the storage symbol with the
Thumb state bit set. Three corrected WFI QEMU attempts were stopped before
the reboot point by the emulator's early startup variability; two forced
stops left fsck errors on their disposable data copies. A controlled QEMU
run changed only the two idle-site instructions back to the known spinning
path while keeping the corrected storage and timer images. It reached the
scheduled `MACH Reboot`, exited through modeled WDOG0 without QMP, left the
data clean bit set, passed fsck (exit 0), and preserved the root hash. It
did not print `BOOT_TIME` before the 90-second reboot; the first phone run
did reach that marker. The corrected timer was staged on AHVBOOT and verified
by SHA-256 over Jumpdrive UART for the physical retest.

The first corrected 720-second phone run reached `BOOT_TIME` at 34 seconds,
printed 37 heartbeats with rising idle/WFI counters, and recorded zero queue
waits, overflow uses, failed request starts, CMD17/CMD24 failures, or error
completions. The BSD reboot callback fired at 728 seconds, `MACH Reboot`
followed at 731 seconds, and the phone returned to Jumpdrive through WDOG0
without a manual reset. A full data copy through Jumpdrive UART before USB
host attach had its clean bit set and passed read-only fsck (exit 0); the
root hash remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Battery changed from 31% / 3.754 V before boot to 27% / 3.740 V after
recovery, when Jumpdrive again reported charging. This is one of the two
required consecutive clean runs. Its full data copy is the rollback for the
second run. Jumpdrive was temporarily set to the previously authorized
900 mA USB input limit for recharge, with a 900 mA readback, good USB health
and charging state; the previous 500 mA limit was restored before boot.

The second consecutive 720-second phone run used the same staged kernel,
storage, and timer hashes, with the first run's fsck-clean data volume left
in place. The battery read 34% / 3.830 V and Charging in Jumpdrive at the
restored 500 mA USB input limit before boot. It reached `BOOT_TIME` at about
70 seconds, printed 37 heartbeats with rising idle/WFI counters, and had no
queue waits, overflow uses, failed request starts, CMD17/CMD24 failures,
drain failures, or error completions. The BSD reboot callback fired at 728
seconds and the phone returned to Jumpdrive through WDOG0 at 731 seconds.
The full 512 MiB data copy taken through Jumpdrive UART before USB host
attach has SHA-256
`d3016b5e1cda3e968528ad076ab7343f4c591abb34bd67ed48b6a9554f419137`,
its clean bit is set, and read-only fsck exits 0. The root hash remains
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Jumpdrive then read 26% / 3.735 V, Charging. Thus two consecutive timed
phone boots passed the storage integrity gate without a manual reset or
data repair. Both observed zero overflow uses, so the overflow path remains
unexercised on physical hardware; its build and log-retention checks do not
establish behavior under actual queue saturation. The battery drop remains
a separate power problem.

## Read-only USB-C GPIO comparison, 2026-09-28

After the two clean storage runs, a 90-second diagnostic compared PIO PD/PH
and R_PIO PL configuration and data registers. Jumpdrive's live Linux device
tree identifies ANX7688 `enable-gpios` as PD10 (active low), reset as PD6,
the 1.0 V supply enable as PD11, VCONN as PD9, cable detection as PL8, and
USB0 VBUS detection as PL9. The tree marks the PMIC `drivevbus` regulator
disabled. These identifications use the exact tree exported by this phone,
not a schematic for another revision.

| Pin | Jumpdrive while charging | XNU at the 30-second probe |
| --- | --- | --- |
| PD6, ANX reset | output, low | disabled mux, low latch |
| PD9, VCONN enable | output, high | disabled mux, low latch |
| PD10, ANX enable | output, low | disabled mux, low latch |
| PD11, ANX 1.0 V supply | output, high | disabled mux, low latch |
| PL8, ANX cable detect | mux 6, high | disabled mux, low |
| PL9, USB0 VBUS detect | mux 6, low | disabled mux, low |

PD/PH/PL have other Linux-vs-bootloader differences. PH10's high-to-low
change is expected from the headless backlight callback. At the same XNU
snapshot, PMIC `00=a3` still indicated present but unusable VBUS,
`01=30` no charging, `2f=10` unclassified BC source, `30=01`, and
`35=18`. The probe reached `BOOT_TIME` near 41 seconds and returned through
the timed BSD reboot/WDOG0 path near 103 seconds. The full data partition
was copied through Jumpdrive UART before host attach: its clean bit was set,
read-only fsck exited 0, and the root SHA-256 stayed
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Jumpdrive battery readings were 29% / 3.744 V before and 27% / 3.737 V
after. The validated 720-second timer was restored on AHVBOOT and verified
by hash; storage was unchanged.

The GPIO difference shows that the boot chain does not leave the ANX7688
powered and cable-detect pins configured as Linux does. It does **not** prove
that this causes the unusable VBUS on the current USB-A source. The
[PinePhone ANX7688 developer's charging explanation](https://xnux.eu/devices/feature/anx7688.html)
states that USB-A/BC1.2 charging can work with ANX7688 shut down, while
USB-C PD requires controller initialization. Changing all Linux pin states
at once would also enable VCONN and possible source-path hardware, so the
next power experiment must isolate the sink path and measure PMIC status
before any such writes. The current run changed no USB-C GPIO state.

The diagnostic first exposed an unsupported PD read in QEMU, then an
incorrect R_PIO virtual mapping in the probe; neither failed image was
staged on the phone. QEMU now returns read-only zero for unmodeled PD/PH/PL
configuration registers, and the probe maps R_PIO as its own Device page.
The corrected disposable QEMU run printed all 15 GPIO values, reached
`BOOT_TIME`, rebooted through WDOG0, and passed data fsck with the root
unchanged. The physical probe printed all 15 values without an abort.
[Compact evidence](../validation/pinephone-usbc-gpio-diff-2026-09-28.json)
records the register snapshots and cleanup hashes.

## Defined ANX7688 inactive state and USB charging, 2026-09-28

The owner identified the phone as the postmarketOS Community Edition.
[PINE64's revision list](https://pine64.org/documentation/PinePhone/Revisions/)
associates that edition with board v1.2a, on which PL9 is tied to DRVVBUS;
the live device tree itself says only “PinePhone (1.2)” and does not prove
the subrevision. A read-only XNU trial without the OFF change set PL9 to
GPIO input with no pull and read it high at both 5 and 45 seconds, while
PMIC `00=a3, 01=30, 2f=10` still indicated unusable VBUS and no charging.
Jumpdrive had read PL9 low while charging. This supports, but does not
electrically prove, the suspected asserted DRVVBUS path. The 90-second PL9
trial returned through WDOG0, left data clean with fsck exit 0, preserved
the root hash, and restored its original timer afterward.

A separate 90-second phone experiment drove only four ANX control pins to
the defined inactive state: PD10 high (active-low enable disabled), PD6 low,
PD11 low (1.0 V rail off), and PD9 low (VCONN off). It never drove PL9 or a
VBUS source path. The XNU hook preloaded output latches before changing
the pin muxes and verified its own readback. At 5 and 45 seconds, PMIC
changed to `00=fb, 01=70, 2f=30`: VBUS valid and charger active. REG00 bit
2 was still zero, so this short test alone did not establish net charging.
It reached `BOOT_TIME` at 28 seconds, returned to Jumpdrive automatically at
101 seconds, and passed data fsck with the root unchanged.

The permanent handoff uses the exact 2470-byte U-Boot native script. It
reclaims two diagnostic echo lines to fit guarded commands for GPIO
106/102/105/107 (PD10/6/9/11), before loading native files. U-Boot's
existing GPIO 114 command and Sunxi bank numbering establish that mapping.
The script retains its size and regenerated CRC; the one-shot selector's
size guard remains valid. The timer hook also reasserts the OFF state with
read-modify-write operations after storage bootstrap. A source search found
no later NuttX writes to these four pins. The phone's UART shows all four
U-Boot commands succeeding and the XNU hook verifying the resulting pins.
The earlier all-`7` PD configuration was observed in a diagnostic **without**
these U-Boot commands; it does not by itself establish that XNU resets the
configured bank.

The 720-second USB phone trial started at 29% / 3.747 V in Jumpdrive.
PMIC samples at 5 and 45 seconds were `00=fb, 01=70, 2f=30`; at 600
seconds they were `00=ff, 01=70, 2f=30`, with REG00 bit 2 indicating
battery-current direction toward charging. The BSD timer fired at 726
seconds, WDOG0 returned the phone to Jumpdrive at 739 seconds, and the
immediate recovery reading was 31% / 3.756 V, Charging. Thus the battery
gained two percentage points over this matched-length headless USB run.
There were no queue-full, failed-start, or panic lines. The full 512 MiB
data volume was copied over UART before USB host access; SHA-256 is
`dabad72e977298210f84b5f8fc2737dc5af66df102d61f28cb5134de1c82f6a9`,
the clean bit is set, fsck exits 0, and the root hash remains
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The exact previous script and timer remain in AHVBOOT's
`native/rollback-anx-20260928` directory.

This run did **not** print `BOOT_TIME`, but it reached the same mDNSResponder,
AppleM68Buttons HID-user-client, AES and 13 power-client attach events as the
subsequent matched control that did print it. Both runs had 37 heartbeat PC
samples; 32 of the missing-marker run's samples were in `_machine_idle`,
and its idle/WFI counters kept rising. The only userspace PC sample was
PID 25 in `libSystem.B.dylib` `_spin_lock+8` with LR in `_szone_malloc`,
after the timed reboot callback fired; it does not identify a process
blocking boot. The one-shot 58-thread kernel snapshot fired because console
and storage activity were quiet, not because the CPU stopped. The recovered
data has no new CrashReporter file and only familiar BTServer messages.

For a direct control, the exact data image used before the successful 90-second
ANX OFF test was restored. The current 512 MiB image was backed up first;
only its 25 differing sectors were written through Jumpdrive UART, guarded
by full-partition pre/post SHA-256 and an unchanged root hash. The same
2470-byte U-Boot script, timer, kernel and native modules then ran for 720
seconds. `BOOT_TIME` appeared at 29.5 seconds, but the HID and power-client
sequence matched the missing-marker run. Automatic BSD/WDOG0 reboot returned
to Jumpdrive at 729 seconds. Battery rose 31% to 33% on USB; the post-run
data clean bit was set, fsck exited 0 and the root hash was unchanged. The
four requested run-state targets—`/var/run`, `/var/tmp`, `SBShutdownCookie`
and lockdown `data_ark`—were byte-identical in the good and missing-marker
images. At the extracted-file level, only `logs/BTServer/stderr` differed.
These results do **not** show a data-induced boot stall.

The root image has a syslogd launch job but no `/private/etc/syslog.conf`.
A console-routing race after syslogd startup plausibly explains why
launchd's `BOOT_TIME` message is sometimes absent, although the precise
message route has not been traced. Use the HID attach plus power-client
sequence, storage health and idle heartbeat as physical progress markers;
do not classify a run by `BOOT_TIME` alone. A disposable QEMU repeat using
the earlier post-run data also missed `BOOT_TIME` and reached WDOG0 reboot,
but did **not** print the matching HID sequence, so its userland progress
remains inconclusive. The physical Apple tree already omits the old
`als,isl29003` node. [Compact evidence](../validation/pinephone-anx-off-charging-2026-09-28.json)
records both matched physical runs and the QEMU limit.

To locate any later PD writer, a separate read-only 90-second diagnostic
sampled PD_CFG0/1 on each timer tick after storage bootstrap. It recorded
PB_CFG0, PC_CFG0/1/2, PH_CFG0/1 and the interrupted PC/LR/PID on the first
change, then would print the captured values at the next heartbeat. The
guarded U-Boot and A32 handoff probes both reported PD_CFG0=`71777777`,
PD_CFG1=`77771117`. On the real phone the new pre-ANX snapshot, taken after
storage bootstrap but before the XNU OFF-state hook, reported the **same**
values. The post-hook snapshot was identical. No first-change event appeared
in the 90-second run; timer IRQs and five heartbeats continued, `BOOT_TIME`
printed at 27 seconds, and BSD/WDOG0 returned to Jumpdrive at 100 seconds.
Thus there is no observed persistent PD reset in this current bundle through
that window. The earlier claim that XNU must reset PD to all `7` was too
strong. A transient change between ticks or a difference in the older boot
script remains possible; no reset writer can be named from these data.
QEMU passed a matching 90-second smoke run with clean fsck and unchanged root.
Its PIO model was extended only to return the reset value for the read-only
PB_CFG0 probe; QEMU did not execute the guarded U-Boot script and therefore
started with PD_CFG0/1 all `7` before the XNU hook.
The full post-run data copy was taken through Jumpdrive UART before any host
mass-storage access: clean bit set, fsck exit 0, SHA-256
`e57a547f9bb9b92a1ea309dcd77ef85e9691282b42acac3acbe6d0d03b082316`.
The root hash was unchanged, the battery read 33% at 3.758 V and Charging,
and the production initializer, script and 12-minute timer were restored and
read back at their pinned hashes. The recovery selector again read `D`.
