# PinePhone MMC2/eMMC contract

Historical checkpoint and subsequent diagnostic record. Current physical
XNU/UI, writable data, clean reboot and recovery results are summarized in
[current status](51-project-status.md). Older per-run statements below do not
replace that summary; QEMU and physical acceptance remain separate.

Active issue: AHV-024. The [A64 device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi) places MMC2 at `0x01c11000`, GIC SPI 62. The [PinePhone board description](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi) connects its non-removable eMMC there. MMC0 at `0x01c0f000`, SPI 60, remains the removable microSD slot. Treating MMC0 as the eMMC would test the wrong board path.

## Implemented contract

QEMU patch 25 adds a second Allwinner host to `applehv-pinephone-contract` and attaches a distinct synthetic eMMC card from `-drive if=sd,index=1`. Index 0 remains the SD card on MMC0. The MMC2 host is visible only after its AHB gate and reset bits are set. The partial CCU and PC pin registers can be read back; their actual timing, voltage and electrical effects are not modeled. The eMMC card provides a synthetic identity, CMD1 operating condition, host-assigned RCA, CSD, 512-byte EXT_CSD with backend sector count, selected user-area commands and bounded CMD6 settings. Unsupported boot, RPMB, erase and partition-selection commands return an error. A read-only backend rejects CMD24; a writable disposable backend persists a sector.

Original [board preparation](../platform/native/pinephone-xnu-storage/EMMC.md) configures PC5/6 and PC8–16, MMC2 gate/reset, an OSC24M-derived 400 kHz one-bit identification clock and bounded reset/update completion. Its power-ready callback and exclusive-owner assertion are mandatory. The read-only transport then discovers the card and reads sectors. A separate MMC2 profile now connects this board and transport code to the original XNU block-device adapter in the partial QEMU machine. The power-ready and exclusive-owner callbacks in that diagnostic are synthetic preconditions; their physical AArch32 handoff is unverified. The measured Jumpdrive eMMC CID/capacity does not prove those handoff preconditions.

## Reproducible checks and evidence

With `vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64` built from [source lock](../integrations/sources.json), run the original synthetic fixtures into fresh output directories:

```sh
python3 scripts/check_pinephone_emmc.py --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 --out work/my-emmc-readonly
python3 scripts/check_pinephone_emmc.py --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 --out work/my-emmc-writable --writable
python3 scripts/run_pinephone_emmc_guest.py --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 --out work/my-emmc-guest
python3 scripts/run_pinephone_emmc_guest.py --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 --out work/my-emmc-corrupt --corrupt
```

The final local QEMU binary SHA-256 is `f02eb6fdbb3e9df555d349dec1def6c8eccdf2307622581d7418cac15d5e2f7a`. The four same-binary reports are `work/pinephone-emmc-qtest-ro-release/report.json`, `work/pinephone-emmc-qtest-rw-release/report.json`, `work/pinephone-emmc-guest-release2/report.json` and `work/pinephone-emmc-guest-bad-release2/report.json`. The first two exercise MMC2 registers, card identity, EXT_CSD, sector read, read-only rejection or writable readback, plus MMC0's separate SD CMD55/ACMD41 path. The original AArch32 guest links the board and transport sources, reaches `BOARD_READY`, `CARD_READY` and `READ_PASS`; its one-byte corruption control reports `FAIL_DATA`. Host board tests also cover missing ownership/power, readback failure, stuck reset and clock-update timeout. These are synthetic QEMU and host tests, not iPhone OS or physical PinePhone execution.

The private native XNU run `work/native-xnu-emmc-run-004/report.json` used a disposable copy of the exact-capacity installed layout with the iPod touch 1G iPhone OS 1.1.4 HFSX root. Its unchanged QEMU binary and input hashes show MMC2 card discovery, 10,462 sector reads and XNU selection of `BSD root: disk0s1`. The UART records `/dev/disk0s1 on / (hfs, local, read-only, noatime)` and `launchd[1]`. Subsequent `fsck_hfs` reports `NO WRITE ACCESS` and `UNEXPECTED INCONSISTENCY`; `mount_hfs` cannot remount the volume for writing. [Apple's diskdev_cmds-332.14 `fsck_hfs` source](https://raw.githubusercontent.com/apple-oss-distributions/diskdev_cmds/diskdev_cmds-332.14/fsck_hfs.tproj/fsck_hfs.c) calls `pfatal("NO WRITE ACCESS")` in preen mode when its write-open fails, before `CheckHFS`; these lines alone do not establish a corrupt or dirty HFS volume. A fresh-object MMC0 regression selected its original root in `work/native-xnu-sd-regression-run-001/report.json`.

The follow-up provider enables writes only with an explicit bounded root/data LBA range and only when EXT_CSD reports the card cache disabled (CACHE_CTRL zero). Its CMD24 path waits for data completion and card readiness, checks CMD13 status, and compares a CMD17 readback; failures invalidate the card state. In `work/native-xnu-emmc-write-run-001/report.json`, original XNU issued 2,205 successful sector-write callbacks on a disposable card copy. It still reports `/` as read-only, but mounts `disk0s2` at `/private/var` and reaches launchd `BOOT_TIME`. `work/native-xnu-emmc-write-run-001/write-sector-verification-v2.json` checks all 2,139 unique logged LBAs against the modified image; 55 sectors differed from the original image. A separate QEMU process in `work/native-xnu-emmc-fresh-read-001/report.json` reread changed root LBA 6744 and data LBA 763944 through MMC2; both matched the modified copy and differed from the untouched installed-layout source. This verifies cross-process sector persistence in QEMU. The QEMU backend does not propagate every host write error to the card status, so an unchanged-sector write failure could still be missed. Root writable remount, all settings persistence, power-loss durability, an interactive graphical session, and physical eMMC writes remain unverified.

## Physical PinePhone read-only result, 26 September 2026

The [eMMC installation record](75-pinephone-emmc-preparation.md) confirms the physical user-area contents through Jumpdrive and a read-only USB readback. A later one-shot physical XNU boot now exercises MMC2 itself. The first UART control timed out updating the MMC2 clock: the command register kept the START bit set. The adapter had used original XNU's late `_ml_io_map` result directly. A private binding then remapped the two I/O pages with XNU's early non-cacheable L2 descriptor path. This changed the next measured stop: MMC2 NTSR bit 31 read back as zero. The [Linux sunxi MMC driver](https://github.com/torvalds/linux/blob/v6.18/drivers/mmc/host/sunxi-mmc.c#L779-L788) documents that the A64 eMMC controller lacks this mode switch and ignores writes to it. The tracked board preparation no longer requires that bit to read back as set; a synthetic host test models the ignored write.

With both changes, physical XNU reported `capacity blocks=61071360`, initialized the read-only card, registered `AppleHVA64MMCBlockDevice`, discovered the GPT's two HFS partitions and printed `BSD root: disk0s1, major 14, minor 1`. Its last logged storage completion was sequence 472. A second physical boot removed the temporary continuous PC samples from the timer module and reached the same last completion. Both boots returned to Jumpdrive without a visible panic, HFS mount, launchd line or established reset cause. The original root and data partitions were not written by this adapter. [The compact physical record](../validation/pinephone-native-emmc-2026-09-26.json) identifies the private UART captures and module hashes. The private mapping binds exact 4A102 kernel addresses and is not redistributed.

Next acceptance is a physical `/dev/disk0s1 on /` mount and launchd line over UART, followed by power, ownership and cache/flush validation before physical writes. Touchscreen, Wi-Fi and modem remain unvalidated.

The later [user SWP investigation](79-pinephone-aarch32-swp.md) found why the
physical log previously stopped at completion 472: user code repeatedly
trapped on an obsolete ARM swap instruction. With the experimental
compatibility binding, run 031 advanced to completion 6,299 before a
spontaneous reset. Run 032 disabled routine transfer tracing and reached a
second SWP call site before another spontaneous reset. The quiet run has no
per-sector counter; neither run establishes the HFS mount or launchd.

## Superseding physical results, 27 September 2026

A charged run now verifies root mount and launchd/launchctl. A disposable
sector write survived reboot and was restored. The physical timebase was
corrected to 24 MHz. Physical run 043 mounts data writable and reaches
launchd `BOOT_TIME`, with no transport failure or panic during 600 seconds.
It rejects 138 root writes; a bounded root/data candidate is built but not
staged. Guest-file persistence and a clean reboot remain unverified. Enabled card cache remains refused,
but advertised capacity with CACHE_CTRL zero is accepted. See
[the current clock/storage record](80-pinephone-clock-and-storage-reliability.md)
for hashes, limitations and writable-filesystem acceptance. Earlier milestone
statements above describe their individual runs.

## Model feedback from the phone

QEMU patch 47 now ignores MMC2 NTSR bit 31, preserving MMC0 behavior. The
updated QTest fails against the former binary and passes with the correction;
original AArch32 board/transport reads and corrupted-sector rejection also
pass. The current native storage candidate runs under QEMU with the phone's
24 MHz tree and nonsecure IRQ adaptations. Headless userspace and sector
persistence are observed, while sleep and post-run filesystem integrity
remain open. See [the current emulator record](81-pinephone-qemu-physical-feedback.md).
