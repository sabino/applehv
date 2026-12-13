# 118. AHVBOOT 1 GiB migration review

The owner requests the concrete in-place growth plan on 6 October 2026 and
requires gap inspection, exact GPT writes, reserved OS entries and rollback
commands before approving any write. The owner approved the exact sealed plan;
the raw migration and scoped host rule are now installed. The preparation
[compact receipt](../validation/pinephone-ahvboot-growth-plan-2026-10-06.json)
pins the artifacts. The complete private review is
`work/ahvboot-growth-20261006-001/PLAN.md`, SHA-256
`5b1a8cc384761159451438736f114ca08faa6d4f298c283efe64df9b0dd07a30`.

The [execution receipt](../validation/pinephone-ahvboot-growth-2026-10-06.json)
records the physical result and remaining routing/recovery gates. The sealed
private plan retains its original pre-approval wording and bytes.

## Media inspection and layout

Fresh enlarged-RAM recovery passes all 14 intervals with protected storage
unchanged, clean 7E18 volumes and automount restored. The eMMC has 61,071,360
512-byte sectors. Both GPTs and their identical arrays pass CRC checks.
AHVBOOT has 5,935,104 bytes free (5.66 MiB) after the isolated hand trials.

The 1,127 MiB gap contains 809,262,646 nonzero bytes. All one-MiB chunks are
populated. AArch64 ELF fragments and ext4 records support an old Linux
filesystem inference: backup groups 7 and 9 independently imply the same
244 MiB-to-disk-end extent. Its original primary superblock, now inside N45
root, has no ext magic. Field geometry follows the
[Linux ext4 documentation](https://www.kernel.org/doc/html/latest/filesystems/ext4/super.html).
Individual old files were not reconstructed or declared expendable.

The entire gap is backed up, fsynced and rehashed:
`41dbccd728974023fdb5727e04465b3558ac4c13adf413e4371e879f6de6d7c5`.
Approval must cover overwriting its first 896 MiB, containing 649,663,716
nonzero bytes; the last 231 MiB stays unchanged. Original FAT, both GPTs,
boot prefix and the full original 7E18 rollback are retained.

| Entry / region | First sector | Last sector | Change |
| --- | ---: | ---: | --- |
| 1: N45 root | 2,048 | 575,463 | None |
| 2: N45 data | 575,488 | 1,624,063 | None |
| 3: AHVBOOT | 1,624,064 | 3,721,215 | End grows from 1,886,207; 1 GiB |
| Remaining gap | 3,721,216 | 4,194,303 | None; 231 MiB |
| 4: M68 reserved | 4,194,304 | 6,291,455 | GPT entry only |
| 5: 7E18 reserved | 6,291,456 | 8,388,607 | GPT entry only |

Entry 3 retains its number, start, GUID, type, name and attribute 4. Entries
1/2, unused entries 6–128, disk GUID and protective MBR remain identical.
New entries use Linux reserved type `8da63339-0007-60c0-c436-083ac8230908`,
checked against [util-linux's type table](https://github.com/util-linux/util-linux/blob/master/include/pt-gpt-partnames.h).
`GUID:63` is an additional project hint; the udev rule enforces non-automount.
No OS payload is moved, formatted or written.

## Exact publication and host rule

First write the prepared 1 GiB FAT image at byte 831,520,768. Then publish six
512-byte GPT sectors, checking preimages, flushing and reading back each:

| Order | Payload | LBA | Byte offset |
| ---: | --- | ---: | ---: |
| 1 | Backup array, entries 1–4 | 61,071,327 | 31,268,519,424 |
| 2 | Backup array, entries 5–8 | 61,071,328 | 31,268,519,936 |
| 3 | Backup header | 61,071,359 | 31,268,535,808 |
| 4 | Primary array, entries 1–4 | 2 | 1,024 |
| 5 | Primary array, entries 5–8 | 3 | 1,536 |
| 6 | Primary header | 1 | 512 |

Only 228 bytes differ inside those 3,072 GPT bytes. New array CRC is
`c3a2f627`; primary/backup header CRCs are `51c4c353` / `edeb935b`.
The sealed plan records every payload SHA-256 and complete syntax-checked
`WRITE-COMMANDS.sh` / `ROLLBACK-COMMANDS.sh`. Read-only preflight requires the
reviewed plan hash, artifact hashes, exact CID/USB identity, matching original
GPT/FAT/gap and no mounted phone filesystem. microSD receives no writes.

The host FAT32 candidate preserves all 215 file contents, paths and DOS
attributes, including retained rollbacks and trials. UUID remains `57A8-B3DE`,
label remains `AHVBOOT`; free space is 943,460,352 bytes (899.75 MiB).
Candidate SHA-256:
`7d9f4642513020d20c502261d558e2631dbeef472c9dff15786ff5dffcd98850`.
Production profile promotion is separate; no boot-file content changes.
The old FAT's only fsck issue is its dirty flag. A host reflink clears only
byte 37 of sector 0 and passes fsck; the original backup stays unchanged.
The fresh candidate passes `fsck.fat -n`. Existing private mtools is reused.

Before exposing the new GPT, retain the N45 1/2 rule and add to
`/etc/udev/rules.d/61-applehv-jumpdrive-noautomount.rules`:

```udev
SUBSYSTEM=="block", ENV{DEVTYPE}=="partition", ENV{ID_SERIAL}=="JumpDriv_e_eMMC_Jumpdrive-0:0", ENV{ID_PART_ENTRY_TYPE}=="8da63339-0007-60c0-c436-083ac8230908", ENV{ID_PART_ENTRY_NUMBER}=="4|5", ENV{UDISKS_IGNORE}="1", ENV{UDISKS_AUTO}="0"
```

`udevadm verify` passes. The owner installed and reloaded the approved rule
after host authentication was required. Its exact bytes match the candidate.
Fresh runtime properties for entries 4/5 report the reserved type,
`UDISKS_IGNORE=1`, `UDISKS_AUTO=0` and UDisks `HintIgnore=true`. The existing
raw-access rule and AHVBOOT/microSD automount policy stay unchanged.

## Rollback and acceptance

Restore old FAT's 128 MiB, only the overwritten first 896 MiB of the full-gap
backup, and the six original GPT sectors, backup first. The remaining 231 MiB,
bootloader and OS windows receive no rollback write. Require the old FAT,
both GPTs and the entire gap to match original hashes, then restore the old
host rule. The sealed plan contains every exact command and backup hash.

The regular-file simulation passes exact forward writes and rollback;
independent `sfdisk --verify` accepts the candidate. At least one GPT copy is
CRC-valid after every sector step. Protected boundary markers, bootloader
bytes and remaining gap stay unchanged; all rollback-region hashes return
exactly. These fixtures are not full-phone backups. Final read-only preflight
verifies unchanged live GPT/FAT/gap against the sealed backups.

After approval require protected readbacks, FAT/file/UUID and udev checks,
then normal selector-to-7E18 boot through AHVBOOT with continuous UART and
clean recovery. Exercise N45's physical GPT consumer and M68 routing before
retiring any fallback. Resume udiskie/gvfs on every finish/pause. Accepted
profile promotion and ordinary restart of relocated RAM follow, then graphics
measurements and USB enumeration.

## Physical execution, 6 October 2026

The unchanged reviewed command list passed its exact plan/artifact, CID,
unmounted-media and original-preimage guards, then wrote the FAT image and
six GPT sectors in the published order. All per-write readbacks passed.
Fresh read-only USB re-enumeration and recovery passed all 14 intervals,
both GPT CRCs and independent `sfdisk --verify`. All 215 file contents, paths
and DOS attributes match, FAT fsck exits 0 and the UUID/label are preserved.
The full physical FAT readback matches the candidate SHA-256 above.
All OS payloads, microSD and the remaining 231 MiB are byte-identical.
The boot prefix differs only by the approved GPT metadata. Automount resumed.

The unchanged microSD router then loaded the selector FIT from FAT32,
verified its hashes, displayed the menu and chose 3. The retained, previously
owner-accepted enlarged-RAM 7E18 COW trial loaded through guarded
`fatload mmc 1:3` / `source`, mounted stock root and published display, touch
and battery. The owner accepts lock/home, touch and Power-slider shutdown.
The passive hand capture records stock sync/unmount, zero busy buffers,
`physical-writes=0`, successful native drain and AXP803 OFF_CTRL `0xc3`.
No panic or signing failure appears in that hand capture.

Two orchestration errors are retained as failed attempts: an old AHVBOOT
`boot.scr` was mistaken for the microSD router and refused by its storage-size
guard before XNU; later, an echoed command was mistaken for a status marker.
Both are corrected. Boot and hand captures are separate, with a gap before
the hand question; continuous coverage of the entire boot is not claimed.
The hand capture remained active through the owner's shutdown test and closed
with a remote acknowledgement afterwards.

The first post-hand probe lacked a Jumpdrive UART prompt/export and made no
readback or further write. The passive return capture later records the
unchanged SD router consuming the failure record and booting Jumpdrive. A
separate fresh read-only recovery now passes all 14 regions, all 215 boot
files/attributes, FAT/HFS checks and reserved ignore properties; even the
complete FAT image is unchanged. UART closes with a remote acknowledgement
before recovery and automount resumes afterwards. N45's GPT consumer and M68
routing remain pending; all fallback files and production profiles remain.
The owner's next goal is [eMMC-only boot](119-pinephone-emmc-boot.md).
The staging guards now also reject mounted reserved entries 4/5, while
supporting the original three-entry GPT. Checks pass 64 CTests and 666 Python
tests with three optional skips; the three new guard tests use synthetic
files and require no phone access.
