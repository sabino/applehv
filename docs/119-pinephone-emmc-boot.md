# 119. PinePhone eMMC-only boot

The owner's 6 October goal is daily boot without microSD: the visible selector,
all three iOS profiles and Jumpdrive reside on the installed 1 GiB AHVBOOT.
The existing recovery SD remains an independent override. AHV-055 records the
work; [the preparation receipt](../validation/pinephone-emmc-boot-plan-2026-10-06.json)
separates static/synthetic checks from pending physical acceptance.

Current acceptance: SD-free eMMC Jumpdrive and RTC-only automatic stall
recovery pass. The owner accepts the SD-absent enlarged-RAM 7E18 COW trial's
Camera preview, shutter/thumbnail, opening the photo in Photos and complete
Power-slider shutdown. Continuous UART records clean Camera cleanup, stock
`RB_HALT`, native drain and the PMIC request. After reinsertion, SD U-Boot
2020.07 and its unchanged router boot Jumpdrive, confirming the SD override.
Daily production-profile promotion and both legacy menu entries remain
pending; this trial's new photo was RAM-only. Retain Tow-Boot in hardware
boot0; no bootloader write is needed. Initial staging records below remain
historical receipts.

The complete two-loader comparison now passes with an identical original
snapshot Image: 26 raw records differ, and the installed 7E18 Camera and
existing masked peripheral policies account for or preserve them. The single
SD probe recovers automatically in 25.589 seconds; fresh recovery passes
14 intervals/265 boot files, unchanged protected OS/SD bytes and clean
7E18/FAT. [The diff and ownership decisions](120-pinephone-firmware-handoff.md)
also record unimplemented Wi-Fi/vibration/Type-C power gates and the stricter
legacy Camera guard. Both probe allowances are consumed. Daily production
promotions and legacy SD-free menu acceptance remain pending.

## Existing loader and discovery

The preserved first MiB identifies a valid 32 KiB eGON SPL at byte 131,072,
board `sun50i-a64-pinephone`, followed by U-Boot 2020.07 built 1 September 2020
at 15:23:26 +0200. The SPL checksum passes. Its embedded environment runs
distro boot, prioritizes the MMC device from which SPL booted, lists bootable
partitions, and searches `/` and `/boot/` for `boot.scr.uimg` and `boot.scr`.
Required command strings include fatload, source, crc32, itest, booti, bootm
and unzip; gzip diagnostics are also present. These are static facts, not
proof of executing this particular eMMC loader. Factory/postmarketOS origin
is not established by the version string.

The later SD-free physical boot identifies the active firmware as **Tow-Boot
2023.07 007, variant mmcboot**, with SPL reporting MMC2. Read-only inspection
finds its eGON/SPL and Tow-Boot strings in the separate 4 MiB eMMC hardware
boot0 partition, SHA-256
`e25990933e7a70a383aaa762ceccb06f4567ff3adf9780302a3697bc55bfbb26`.
Both hardware boot partitions retain `force_ro=1`; boot1 has SHA-256
`bb9f8df61474d25e71fa00722318cd387396ca1736605e1248821cc0de3d3af8`.
The user-area U-Boot 2020.07 above remains intact. This distinction explains
why the preserved prefix alone did not identify the firmware actually used.
[Tow-Boot's PinePhone documentation](https://tow-boot.org/devices/pine64-pinephoneA64.html)
describes this separate eMMC Boot storage and the hardware SD-first priority.

Keep the working Tow-Boot. It discovers AHVBOOT `mmc 1:3 /boot.scr`, executes
the guarded eMMC recovery path, and loads/decompresses the unchanged selector
FIT. UART records the visible menu accepting R, persisting that RTC record,
resetting and automatically loading eMMC Jumpdrive. No bootloader replacement
or environment write is needed.

The pinned [U-Boot distro environment](https://github.com/u-boot/u-boot/blob/v2020.07/include/config_distro_bootcmd.h)
and [GPT reader](https://github.com/u-boot/u-boot/blob/v2020.07/disk/part_efi.c)
support discovering AHVBOOT through its existing legacy-bootable attribute 4.
Its number, start, size, GUID and flags need no change. The
[unzip implementation](https://github.com/u-boot/u-boot/blob/v2020.07/cmd/unzip.c)
sets the decompressed `filesize`, which the recovery command checks.
Live SD U-Boot shows eMMC as `mmc 1` and already executes the accepted gzip
selector FIT and original Jumpdrive. SD-absent numbering, eMMC auto-discovery
and command execution now have physical Tow-Boot evidence; the older prefix
is retained as a backup.

Keep the observed working Tow-Boot. No bootloader replacement, saved
environment, PMIC setting, CPU clock, GPT or OS-window write is proposed.
If the loader fails a demonstrated requirement, first present a separate
exact replacement/rollback procedure and verify the known-good recovery SD.

## Files and guarded routing

Only these AHVBOOT files are staged, with exact host rollback and the router
published last:

| Path | Candidate bytes | SHA-256 |
| --- | ---: | --- |
| `/jumpdrive/Image.gz` | 8,914,341 | `5edfd8b7e7e489c1a474c4fa798cc90135d6d191871b9a4868c2831644a4a89f` |
| `/jumpdrive/initramfs.gz` | 1,073,833 | `ba23894a9528c62afd0c137d74aca9a452ded603ac98ef802ee5e32c63336aa1` |
| `/jumpdrive/sun50i-a64-pinephone-1.2.dtb` | 35,950 | `01f56904c6435ac9e55915bf333161372fcba73f8ef2dd91aaa2c820202737e6` |
| `/selector/applehv-selector.itb` | 204,076 | `5d61279a30dcb46284db6b68fc31da6f32b56b1dec56dc299bb16630588108f0` |
| `/selector/report.json` | Build report | Pinned by the staging receipt |
| `/boot.scr` | 6,774 | `07e36e38d7ca83c9ad2f5bef400a6659412b0bb2824b5b2d181c6067600384ae` |

The original selector FIT is byte-identical. Jumpdrive's original kernel,
initramfs and DTB remain byte-identical. Its current script uses root-relative
SD paths; the new original router instead loads the three exact files from
`mmc 1:3 /jumpdrive/`, checks their sizes/CRCs, decompresses the kernel and
uses explicit kernel/DTB/initramfs addresses. Failure of any step prevents
booting incomplete recovery inputs. The legacy AHVBOOT router preimage is
`e81a7d7feb09b23bf782df7d6d7662cb009104c0d9fee42dab97bdfc112147c1`.

The first candidate preserves all three primary profile files and paths.
Size plus CRC gates protect each source. Pending accepted-profile promotion
remains a separate step; routing changes do not claim to have installed the
queued battery, manual-Camera, halt or relocated-RAM production fixes.

Humans retain the four menu entries. Automation gains validated RTC record
`T` (`0x5aab54a5`) at GP_DATA_REG0 `0x01f00100`. The preparation candidate
binds it to the already-installed, manifest/hash-checked
`/profiles/early-stall-proof1/native.guarded.scr`. The choice is consumed,
then failure record `F` is armed before the explicit early-watchdog trial.
Its reset must consume F and load eMMC Jumpdrive automatically. A future
trial changes that binding through a rebuilt, staged router and verified
trial dependencies; it does not edit SD files or use a disk trigger.

AHVONCE remains historical and untouched until real SD-absent automatic
recovery passes. The new router never reads/writes it. The existing SD
router remains byte-identical under the updated builder's default mode.

## Staging and rollback

Finish the preceding protected recovery before staging. The new fresh
post-hand check passes all 14 regions, 215 boot files, FAT/HFS checks and
reserved ignore properties. Keep its full readback as a reflink backup.
Use the normal exact-CID Jumpdrive flow, pause automount only for the active
window, unmount protected entries 1/2/4/5 and AHVBOOT before re-exporting,
then host-mount only AHVBOOT. Never simultaneously mount it on the phone.

The stager dispatches from `router_storage=emmc`; no SD mount is required and
no SD file is written. It checks the live router preimage, every primary
script and all bound trial dependencies before creating a backup or changing
files. Live RO staging dry run passes. Partial-publication fixtures restore
the exact prior tree and remove this attempt's temporary files. Use:

```sh
python3 scripts/stage_pinephone_visible_selector.py \
  --bundle work/emmc-boot-20261006-001/candidate2 \
  --ahvboot-mount /mnt/AHVBOOT \
  --backup work/emmc-boot-20261006-001/stage1/rollback \
  --out work/emmc-boot-20261006-001/stage1/stage-report.json
```

Before that command, the hardware wrapper must complete identity/export and
mount checks; afterwards it syncs/unmounts, restores RO exports, checks files
and protected regions, and resumes the recorded udiskie/gvfs identities in
finally. The backup retains the prior router, selector report/FIT and a
rollback manifest. Rollback restores the prior router first, then the other
prior files, removing only the three new Jumpdrive payloads after checking
they still match this candidate. No unrelated profile, rollback, SD, prefix
or GPT file is removed. Unexpected live hashes stop restoration for inspection.

The explicit restore command first checks every current file against the
staging manifest and every backup against its recorded preimage. Under the
same identity, export and mount guards, review its read-only result with:

```sh
python3 scripts/stage_pinephone_visible_selector.py --restore --dry-run \
  --ahvboot-mount /mnt/AHVBOOT \
  --backup work/emmc-boot-20261006-001/stage1/rollback \
  --out work/emmc-boot-20261006-001/restore-dry-run.json
```

To execute that verified restoration, omit `--dry-run` and use a new output
path, such as `work/emmc-boot-20261006-001/restore-result.json`. Then sync,
unmount, restore RO exports and run protected recovery. This is a rollback
procedure, not a request to revert the currently staged candidate.

A host-only restoration using the actual six staged files and physical-stage
backups passes: it restores the prior router first, restores the old report,
keeps the identical FIT, removes only the three introduced Jumpdrive files,
and preserves unrelated profile files and all backups. Synthetic tests also
cover read-only dry runs, corrupt backups and changed live files refusing
the whole operation before any write. A sync barrier persists the old router
before any recovery payload is removed. The restore change passes 64 CTests
and 679 Python tests, with three optional skips, and the repository audit.

## Hardware gates

1. With continuous UART ready, shut down Jumpdrive, remove SD and cold-power
   the phone. First force RTC R to test the eMMC loader and recovery before
   starting iOS. Record SPL source, U-Boot version, `mmc 1:3` script discovery,
   source/CRC/itest/unzip/booti behavior and eMMC USB enumeration.
2. Recover read-only eMMC and verify every available protected interval,
   unchanged prefix/GPT, staged files and clean FAT/HFS. Report SD intervals
   as absent; do not claim they were re-read while the card was removed.
3. Arm T and reboot once. Observe initializer early stall, WDOG reset and
   automatic eMMC Jumpdrive with no button or UART boot command after reboot.
4. Exercise the visible menu and each iOS entry with UART throughout any hand
   check, clean recovery and accepted-profile promotion gates as appropriate.
5. Reinsert the unchanged SD and prove its SPL/router wins, then repeat the
   complete protected check including SD. Retain it as the emergency override.

The unmodified Jumpdrive initramfs declares `/dev/mmcblk2` as eMMC and
`/dev/mmcblk0` as SD. Both mass-storage LUNs are removable in the live known-good
SD session; an empty SD LUN is therefore possible, but SD-absent eMMC naming,
USB attachment and recovery still require runtime evidence. USB preflight
now requires eMMC alone by default; `--require-microsd` retains the stricter
SD-window gate. This changes no udev or desktop service policy.

After these gates, continue legacy new-layout boots, graphics measurements
and USB enumeration. At the preparation checkpoint before staging below,
thirty focused tests, 64 CTests and 676 Python tests passed, with three
optional skips; repository audit passed. The earlier sandbox attempt could
not start QEMU sockets/Git
fixtures and is retained separately from the successful host-context run.

## Initial filesystem staging

The reviewed six-file operation has executed through the CID-checked normal
AHVBOOT flow. Exact live preimages, all candidate/profile/trial hashes and
protected mount guards pass. Every file readback matches. The full old FAT
and file rollback are retained; exports return to RO and automount resumes.
No prefix, GPT, OS-window or SD file is a staging target. Full post-staging
protected recovery remains pending.

RTC R is written/read back in memory, stock Jumpdrive poweroff is requested
with host filesystems unmounted/RO, and USB disappears. That alone is not a
physical poweroff claim. Continuous passive UART awaits the owner removing SD
and cold-powering the device, choosing R if the menu appears. The
[execution receipt](../validation/pinephone-emmc-boot-2026-10-06.json) records
these distinct facts and unpassed hardware gates.

The first captured boot after the poweroff request instead executes the
unchanged SD router from `mmc 0:1` (3,624 bytes), consumes RTC R and reaches
Jumpdrive. That proves this captured boot used SD; it does not establish
whether the owner subsequently removed the card. The physical SD-free
power-on check remains pending. UART capture continues without a deadline.

## SD-free recovery acceptance

The owner subsequently confirms Jumpdrive working from eMMC with SD removed.
UART and the Jumpdrive shell corroborate it: Tow-Boot reads the 6,774-byte
router from `mmc 1:3`; Linux exposes only `mmcblk2` and its five partitions.
The existing USB preflight selects peripheral mode when the gadget starts
detached. The laptop then reads eMMC through Jumpdrive USB.

An absent card still leaves an empty removable microSD LUN and its host
device node. The initial recovery checker stops before any region read when
that zero-capacity node fails its expected SD size. The corrected checker
uses phone-side media presence and confirms the empty host LUN. The staging
USB preflight now also requires positive host capacity; `--require-microsd`
rejects the empty LUN rather than accepting its pathname.

The subsequent full read-only recovery passes all 12 available regions,
including the complete M68 and 7E18 windows, physical/logical GPTs and boot
prefix. Two SD intervals are recorded as absent. All 218 expected AHVBOOT
files match, FAT/HFS checks pass, reserved entries remain ignored, and
automount resumes. The source change passes 64 CTests and 681 Python tests
with three optional skips and the repository audit. The execution receipt
pins the original failed attempt separately from this passing recovery.

The three iOS menu entries without SD and a fresh reinserted-SD override
remain separate acceptance gates. The early
capture includes incomplete warm-boot attempts; use controlled restart traces
to assess those rather than inferring restart reliability from cold boot.

## RTC-only unattended recovery acceptance

The controlled SD-free trial sets and reads back RTC T once, detaches the
host LUNs after unmounting, then requests one stock Jumpdrive reboot. Passive
UART captures the eMMC router consuming T, sourcing the exact initializer-only
stall and arming F. The initializer watchdog resets the phone; the retained
Tow-Boot consumes F and boots eMMC Jumpdrive automatically. No button/reset
is requested and no UART boot command is sent after the initial reboot.

The next SPL appears 14.336 seconds after the captured initializer entry;
Jumpdrive's shell appears 23.287 seconds after entry. These are UART chunk
timestamps. XNU never starts and no guest filesystem is mounted. The capture
closes with remote acknowledgment. Full post-run read-only recovery again
passes 12 regions and 218 files, with the entire AHVBOOT byte-identical to
the first SD-free recovery. Automount resumes.

The eMMC workflow requires no AHVONCE file; no such file exists on AHVBOOT.
Historical SD material remains untouched. New explicit trials use the
hash-checked T binding and F recovery record. Human menu entries continue
through their normal primary scripts; production promotion remains separate.

## Isolated daily profiles and Tow-Boot trial

The eMMC builder accepts three distinct, validated `/profiles/<name>/`
directories. The router still checks each exact script size and CRC; the
stager checks the live script hash and rejects traversal, duplicate routes,
changed dependencies and custom paths for the historical SD router. Default
SD builds remain unchanged. Install a new profile directory and verify it
before publishing a router that references it; preserve the old directories
and the six-file router rollback.

The prepared `iphone313-emmc-production1` reuses the accepted battery,
enlarged native-driver RAM, clean kernel JPEG, activation, halt and final-only
restart payloads. Only its isolated loader paths and handoff differ. The
loader zeros the reserved 768 KiB native-driver area before loading modules,
clears only WDOG0's enable bit and verifies RTC routing is zero. It preserves
the other watchdog MODE fields and CFG, keeps boot/runtime watchdogs off,
and retains the drained final-restart fallback. The
[pinned U-Boot setexpr implementation](https://github.com/u-boot/u-boot/blob/v2023.07/cmd/setexpr.c)
supports the required 32-bit dereference and bitwise operation. Unsupported
commands stop the guarded loader before kernel entry.

This daily profile is prepared on the host, with dry-run, publication and
explicit rollback checks passing; it is not yet installed or hardware
accepted. Its Apple userland text and CPU clock are unchanged. Its storage
provider enables writes only to the private 7E18 data slice; promotion must
still pass fresh recovery checking every byte outside that slice.

Before promotion, candidate4 changes only the RTC T binding to the existing
`iphone313-ram-cow1` trial. All three primary menu scripts remain byte-identical.
The 6,776-byte router has SHA-256
`7b4037d0281e9331b1cfbd4bcb75c2001044d332c5677b51774d47b11e8ef6bc`.
Six-file staging and readbacks pass, the host FAT rollback is retained,
exports return to RO and automount resumes. UART is ready before requesting
the boot. Tow-Boot sources T, the early watchdog starts, XNU's timer pets it
without a deadline, and launchd starts. Owner UI/Camera acceptance and full
post-run recovery remain pending; trial writes stay in RAM.

These source changes pass 64 CTests and 684 Python tests, with three optional
skips, and the repository audit. The execution receipt separately pins the
host production flow and the physically staged COW trial.

## First 7E18 eMMC hand test and Camera rejection

The owner accepts battery, touch and Power wake under Tow-Boot, but Camera
has no preview. UART reports camera power error -2 at stage 1, before the
power lease becomes active. No `cs_invalid_page` occurs. The Power slider
reaches `reboot(RB_HALT)`, but cleanup returns that earlier startup error as
if restoration had failed and panics before stock unmount. The trial watchdog
returns automatically to Tow-Boot/F/Jumpdrive: the next SPL is 16.801 seconds
after the panic marker, and Jumpdrive is ready after 25.773 seconds. The owner
confirms the apparent shutdown instead restarted into Jumpdrive; poweroff is
recorded as failed.

UART stays open through the complete hand test and recovery, then closes with
remote acknowledgment. Full read-only recovery passes 12 intervals and all
218 boot files. Both complete OS windows, roots/data, GPTs and the boot prefix
remain byte-identical. FAT/HFS checks pass and automount resumes. SD intervals
remain absent. Production promotion is held; AHV-056 tracks the firmware
camera handoff gap.

`ahv_camera_power_cleanup()` now reports restoration errors separately from
the retained Camera startup error. An untouched rejected preflight performs
no cleanup writes; failed restoration after acquisition still keeps ownership
and blocks shutdown until real masked readback succeeds. Camera's existing
off-state and conflicting-voltage guards are unchanged. New diagnostics record
which PMIC reads succeeded, the rejection reason and all five saved values,
so the next trial can distinguish a transfer failure from an enabled rail or
wrong voltage before changing policy.

Synthetic cases exercise every partial PMIC read failure, enabled/voltage
rejection, no-write cleanup, permanent restoration failure and successful retry.
The cross-build checks catch a newly required generic ARM memory-clear helper;
the completed fix passes 64 CTests, 684 Python tests and the repository audit.
The scoped immutable-COW 1.1.4 QEMU regression again reaches `BOOT_TIME` and
`MACH Reboot`, retains manual Camera policy and leaves its logical card unchanged.
It does not model the physical sensor or validate the new PMIC handoff.

The next isolated COW profile reuses the same initializer, kernel, timer and
storage. Its Camera module is 32,156 bytes in the 64 KiB slot. Rebuilding the
accepted input is byte-identical; retargeting the two Camera calls changes only
two original MOVW instruction words and preserves every input entry address.
Dry-run, host publication and explicit rollback preserve the prior tree.
The diagnostic directory and six-file router update are staged and readback
verified; all earlier profile bytes remain unchanged. RTC T is armed and
automount resumes before boot. Passive UART capture is ready before the reboot
request and remains open without a deadline. Physical diagnostic and
clean-shutdown acceptance remain pending.

## Diagnostic result and wider handoff comparison

The diagnostic retains a complete hand test through return to Jumpdrive.
All five PMIC reads succeed and the enabled-rail guard rejects
`0b/15/00/f9/ec`. Camera still has no preview. Cleanup now returns zero;
stock sync/unmount, authoritative volatile-data drain and AXP803 poweroff
request all execute without panic. Physical backlight-off confirmation is
separate from these markers. Fresh recovery passes 12 protected regions and
229 staged files with all OS bytes unchanged, FAT/HFS checks passing and
automount resumed.

The owner requests a full cross-loader power/clock/reset/mux comparison before
any Camera-only policy change. [Chapter 120](120-pinephone-firmware-handoff.md)
defines a read-only probe before native board initialization and the later
per-driver adoption/normalization gates. At that historical checkpoint, no
Camera power guard had been changed. The later verified 7E18 adoption,
owner Camera/poweroff acceptance and complete two-loader comparison are
recorded at the start of this chapter and in Chapter 120.
