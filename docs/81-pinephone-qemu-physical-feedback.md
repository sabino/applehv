# Physical findings carried into QEMU, 27 September 2026

Historical checkpoint and subsequent diagnostic record. Current physical
XNU/UI, writable data, clean reboot and recovery results are summarized in
[current status](51-project-status.md). Older per-run statements below do not
replace that summary; QEMU and physical acceptance remain separate.

Active issue: AHV-024. The phone's progress is reusable in QEMU. Its current
kernel, console, timer and storage candidate execute in the emulator, but
the full tree still starts drivers for absent Samsung hardware. A separate
headless diagnostic reaches writable data mount and original userspace,
then enters an unsupported sleep path. The phone remained undisturbed.

## Emulator corrections

External QEMU commit `0f037d6cdd42c7beadb8e626d47ccba522ee0ce7`, exported
as patch 47 in the [source lock](../integrations/sources.json), changes:

| Contract | Before | After |
| --- | --- | --- |
| PinePhone counter | Default 62.5 MHz | Default 24 MHz, matching the physical measurement |
| Counter and deadline conversion | Whole nanoseconds per tick; a nominal 24 MHz actually counts at about 24.39 MHz | Exact rational conversion with counter/deadline rounding in opposite directions |
| MMC2 NTSR bit 31 | Retains writes | Ignores writes, matching the physical probe |
| Other machines and MMC0 | Existing behavior | Preserved through opt-in CPU and per-host properties |

Counter reads use `floor(ns * Hz / 1e9)`. Deadlines use
`ceil(ticks * 1e9 / Hz)`, saturating at the signed timer limit. Both sides
must agree to avoid early expiration and repeated scheduling before CVAL.
Exact conversion rejects frequencies outside 1 Hz through 1 GHz. The old
integer-scale path remains the default on other machines.

MMC2 provenance is the physical probe and the [Linux v6.18 sunxi MMC driver](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/host/sunxi-mmc.c),
as recorded in [chapter 76](76-pinephone-mmc2-emmc.md). Electrical timing,
voltage switching, physical busy latency, enabled card cache and every host
backend write error remain outside this partial model.

Old private Apple trees advertising 62.5 MHz need an explicit matching CPU
option, `-cpu cortex-a53,cntfrq=62500000`, or a verified tree correction.
Ordinary QEMU `virt` retains its 62.5 MHz default. A 24 MHz machine must not
use an unchanged 62.5 MHz Apple tree.

## Reused phone work and measured continuation

The current storage core includes the accepted-write ledger, yielding sync
binding, calibrated write polling, bounded root/data permission and quiet
progress/failure diagnostics. QEMU executed candidate 044's exact storage
bytes with the phone's kernel, console, timer and corrected tree. Its card
was a disposable copy of the original installed-layout image, not the
phone's currently mounted filesystems. A53 MMU and nonsecure IRQ adaptations
also carried over. The SWP hook is present, but this does not validate its
physical fault, COW or atomicity guarantees. Counter errata, PMIC behavior
and storage latency still require hardware tests.

Private runs `work/native-xnu-qemu-physical-20260927-001` through `006`
retain commands, loader hashes and UART. Inputs remained unchanged:

| Run | Configuration | Result |
| --- | --- | --- |
| 001 | Older QEMU kernel/tree, corrected clock and current storage | EdgeIC writes absent physical address `0x02a02000`; fatal exception |
| 002 | Current phone kernel, timer, console/tree and storage 044 | Same EdgeIC fault after selecting `disk0s1` |
| 003 | Separate tree disables EdgeIC and GPIO matches | Legacy clock controller reads absent address `0x01d00008` |
| 004 | Also disables legacy clock controller | DMA setup writes legacy VIC at `0x02a00140` |
| 005 | Also disables both legacy DMA matches | SHA driver writes legacy VIC at `0x02a01120` |
| 006 | Headless tree disables 34 Samsung/PL080/PL192 compatible matches | Root read-only mount at 17.580 seconds; writable data mount at 17.680 seconds; original userspace services; later `System Sleep` |

Run 006 changes only equal-width compatible values. Its phandle/function
inventory is unchanged, including the pre-existing missing `power_gate`
target. It supplies no replacement providers and does not prove every
consumer can operate without them. This is a QEMU-only diagnostic, not a
staged phone configuration. The native storage and timer can reach early
userspace without those legacy device drivers.

The 180-second observation records at least 75,776 completed requests and
no CMD17/CMD24 failure, request failure, sync-failure message or kernel
abort. The final PC is `0xc005a6d0`, inside this kernel's `ml_arm_sleep`
loop. No literal launchd `BOOT_TIME` line was captured. BTServer directory
warnings also occur in the older successful reference. This run did not
pass its `BOOT_TIME` gate and does not establish graphics or sleep/resume.

## Persistence and integrity limits

Comparison of the complete root/data volume windows found 23 changed root
sectors and 134 changed data sectors. A fresh QEMU process read root LBA
6744 and data LBA 673840 through CMD17. Both matched the changed image and
differed from the immutable source. This proves sector persistence between
processes; it is not guest-file persistence, explicit sync or clean reboot.

Read-only host `fsck_hfs` 540.1 checks returned 8 for both post-run volumes.
The source root already has legacy folder-count findings. The post-run root
also reports **new bitmap under-allocation and a volume-header mismatch**.
The data findings concern `HasFolderCount` flags for catalog IDs 32 and 33.
No repairs were performed. The new root findings cannot be dismissed as the
pre-existing format warnings. The run stopped in the sleep loop without a
clean guest unmount; filesystem integrity acceptance remains open.

## Validation and next acceptance

The [compact evidence](../validation/pinephone-qemu-physical-fidelity-2026-09-27.json)
pins successful and failed controls. The AArch64 binary SHA-256 is
`d815ce42dfd31a2f578c3b31a03cc3d9c63a09b6f48b98e0879bb0ef6367309d`.
Executed checks cover timer rounding/saturation; guest IRQs and missing-group
controls at both frequencies; MMC2 read-only/writable QTests and preserved
MMC0 behavior; original AArch32 reads and corrupted-sector rejection;
CPU-property/error controls; and iPod SYSIC register regression. Both ARM
and AArch64 binaries were rebuilt and passed the SYSIC controls; no new
original iPod guest boot was performed. The prior
binary fails the new frequency and NTSR checks. Patch replay matches the
locked tree. The source suite passes 24 CTests and 383 Python tests.

Next acceptance is a native power policy that avoids unsupported sleep,
then a guest-created file, explicit sync, clean guest restart and exact
guest readback with filesystem checks. Required legacy device providers
must be replaced by A64 implementations before restoring display/input.
Candidate 044 and the diagnostic tree remain unstaged on the phone; these
QEMU results do not establish that wider physical writes fix clean reboot.

The later [idle-power and HFS follow-up](82-pinephone-power-and-hfs-integrity.md)
reached `BOOT_TIME` with a 20-second heartbeat in QEMU and on the phone. It
also traced the `disk0s1` warnings to rejected root writes and retained the
root-write guard because clean filesystem persistence remains unproved.
