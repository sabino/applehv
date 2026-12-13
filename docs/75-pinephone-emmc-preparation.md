# PinePhone eMMC preparation and recovery

Historical checkpoint and subsequent diagnostic record. Current physical
XNU/UI, writable data, clean reboot and recovery results are summarized in
[current status](51-project-status.md). Older per-run statements below do not
replace that summary; QEMU and physical acceptance remain separate.

Active issue: AHV-024. The user has authorized preparing and writing the
PinePhone's eMMC for the native port. The current SD card has been restored
to its original Jumpdrive boot chain and boots recovery successfully. The
exact-capacity candidate has been written to eMMC and independently read back.
This establishes storage contents, not a usable native OS.

## Filesystem inputs

The existing iPod touch 1.1.4 root HFSX image is preserved byte-for-byte. Its
fstab selects `disk0s1` for `/` and `disk0s2` for writable `/private/var`.
A newly formatted 512 MiB HFSX data volume contains only the initial directory
hierarchy, with root/mobile ownership and permissions. No application data,
activation records or device secrets were added. A 128 MiB FAT16 volume holds
recovery boot files and a separate, manual native-console diagnostic.

| Input | Local evidence | Result |
| --- | --- | --- |
| Original root, 293,588,992 bytes | `work/pinephone-emmc-filesystems-001/filesystems.json` | Original hash retained; fstab read directly |
| New data, 536,870,912 bytes | `work/pinephone-emmc-filesystems-002/read_only_verification.json` | HFS checker passes twice; read-only check preserves hash |
| Boot FAT, 134,217,728 bytes | `work/pinephone-emmc-boot-002/report.json` | FAT checker passes; native binary copies read back and hash-match |

The pinned HFS checker 540.1 flags older folder-count metadata in the original
root. Its source describes this as migration from older HFSX versions; the
catalog, extents, allocation bitmap and volume checks report no other issue.
The original root was not repaired. The Linux formatter also omitted a root
folder flag in the new data volume. A fresh copy was repaired and passes the
checker; the sector diff identifies only three changed sectors. Detailed
logs and the checker build compatibility patch are in
`work/emmc-hfs-fsck-001/`. This is not a clean-check claim for the original root.

## Partition and boot policy

The [offline builder](74-pinephone-offline-image-layout.md) preserves root,
data and boot as GPT partitions 1, 2 and 3. The FAT partition is marked for
legacy firmware boot scanning. U-Boot/SPL lives at 128 KiB, with all partitions
starting beyond the first MiB. This avoids the overlap between GPT entries
and the older 8 KiB sunxi loader location. A64 also checks the 128 KiB location
on eMMC. See the [U-Boot Allwinner installation documentation](https://docs.u-boot.org/en/latest/board/allwinner/sunxi.html).

The initially installed default boot files started **Jumpdrive recovery Linux**, which is
useful for inspecting, backing up and writing storage. This is a development
recovery environment. The native XNU target still uses its own A64 adapters.
`/native/native.scr` is an optional, unvalidated U-Boot handoff to the native
console diagnostic. It is not automatically selected and is not a full OS
boot script: its payload still parks after the early iBoot-version console
line, before unvalidated physical storage startup.

The current direct-FEL initializer starts in EL3. TF-A/U-Boot instead delivers
a nonsecure EL2/EL1 entry. The initializer has an EL2 path, but its security,
clock and interrupt prerequisites need independent validation under U-Boot.
A successful direct-FEL run cannot establish this alternate handoff.

## RAM recovery attempt and longer native observation

Pinned U-Boot v2026.01 and TF-A v2.15.0 builds, their hashes, selected PinePhone
1.2 device tree, and nonoverlapping RAM ranges are recorded in
`work/jumpdrive-fel-ram-001/manifest.json`. Physical attempt
`work/jumpdrive-fel-physical-001/` verifies all 164 RAM upload/readback chunks,
including U-Boot and BL31. No recovery display or USB networking appeared in
the 16-second watchdog window, then FEL returned. This is inconclusive about
whether a longer boot would succeed. No storage write occurred.

The user requested longer observation. Physical native run029 disables the
hardware watchdog, with register readback, and starts the current console
candidate without the VM-return terminal stop. Its matching QEMU run reaches
real Darwin boot text with three returning clock IRQs and no FIQ. Camera
observation on the phone shows the loader's `Entering XNU` display; that line
is not printed by XNU. The phone was left executing after camera captures;
physical console initialization is still unverified. A later user-requested power cycle restored FEL access, but cleared the
SRAM journal. A read-only FEL request made during execution had timed out;
the retained USB device descriptor did not indicate a working ROM command
handler. Physical run029 therefore has camera evidence but no recovered
kernel checkpoint log.

## Physical installation and recovery boundary

The final GPT matches the measured eMMC user-area sector count. The earlier
1 GiB offline candidate was not flashed. A full network backup stopped at
about 78% after a transfer timeout; it did not pass archive or source digest
verification. The user then explicitly chose to skip backup and proceed with
the eMMC write. There is **no verified backup** of the old postmarketOS user
area. The incomplete archive was removed. Neither eMMC boot partition nor
the SD Jumpdrive recovery card was written.

The direct installer required the exact USB LUN identity, eMMC CID and
capacity, no mounts, and the pinned full candidate hash. It detached only
the eMMC USB LUN before writing. It wrote 965,755,392 bytes in 232 bounded
chunks, comparing each RAM transfer and eMMC readback to its expected SHA-256.
The changed spans contain the three volumes, primary GPT/first MiB and backup
GPT. The rest of the 31 GiB user area was left untouched and is unallocated
by the new GPT; this was not a secure erase. After partition reread, Jumpdrive
re-exported the eMMC read-only. A separate elevated host readback found no
mounts and matched the first MiB, both GPT copies, all three complete volume
hashes and the same eMMC CID reported by Jumpdrive. Private evidence is in
`work/pinephone-emmc-direct-install-001/report.json` and
`work/pinephone-emmc-direct-install-001/host-verification.json`.

A separate [read-only MMC2 transport](../platform/native/pinephone-xnu-storage/EMMC.md)
has synthetic protocol/timeout/error tests. Board pinmux, clocks and reset
setup now have bounded source code and host tests; physical power/handoff
state and read comparison remain open. A private XNU run mounts the root
read-only through modeled MMC2/eMMC, but physical XNU integration is untested.
The partial QEMU provider has bounded, opt-in CMD24 writes with status and
readback checks, and launchd now reaches `BOOT_TIME` from a disposable eMMC
copy. This does not validate physical cache/flush behavior or a root writable
remount. The partial QEMU machine has a distinct MMC2/eMMC contract; see
[the MMC2 chapter](76-pinephone-mmc2-emmc.md) for evidence and limits.
A recovery image that can access eMMC through Linux does not satisfy those
native-driver gates.

## Assembled offline candidate

`work/pinephone-emmc-image-001/pinephone-standalone.img` is a 1 GiB regular
file. Each copied volume and bootloader hash matches its input; the source
inputs remain unchanged. Independent `fdisk` inspection and `sfdisk --verify`
recognize all three partitions and report no GPT errors. See the
[compact evidence](../validation/pinephone-emmc-preparation.json). This
candidate preceded the exact-capacity image that was later installed. These
offline host checks alone did not establish a physical boot.


A second RAM Jumpdrive attempt verifies the same 164 chunks and explicitly
reads back the standard watchdog as disabled. No recovery screen or new USB
interface appears during more than three minutes of observation. This run is
retained separately under `work/jumpdrive-fel-physical-002/`; the user later
powered off the phone and moved the SD card to the host for recovery.
The earlier preparation changes passed 16 CTests and 304 Python tests
(`work/emmc-preparation-make-test-final.log`) plus repository audit. The later
MMC2 board source passes 17 CTests and 304 Python tests and audit; see the
[MMC2 chapter](76-pinephone-mmc2-emmc.md). The boot scripts inside the private
FAT volume have not been executed
by the full bootloader on hardware or in QEMU.

## Restored SD and recovered storage access

`work/jumpdrive-sd-restore-002/report.json` records restoration of exactly
8192 bytes at SD byte offset 8192 from the original saved boot region. Readback
matches the saved bytes. The rest of the first MiB and all four FAT boot files
are unchanged. No capacity test or repartitioning was performed on this card.
After safe ejection and reinsertion in the phone, the original Jumpdrive boot
successfully exposes both USB storage LUNs and its telnet shell again.

Live read-only inventory identifies the eMMC user area as 61,071,360 sectors
of 512 bytes (31,268,536,320 bytes). The existing postmarketOS partition table
contains a 243 MiB boot partition and the remaining root partition. The host
automounted these partitions on enumeration; they were immediately unmounted
before backup. No filesystem on either exported LUN is mounted by Jumpdrive.
Private identity and shell evidence are retained in
`work/jumpdrive-sd-restore-002/live-inventory.txt`.

The restored SD now boots Jumpdrive rather than FEL. A watchdog reset must
not be described as returning to FEL until an explicit FEL boot path has
been restored. The failed RAM-only U-Boot attempts and the successful original
SD cold boot are separate results.

The exact-capacity image in `work/pinephone-emmc-image-002/` uses
the recovered original U-Boot 2020.07 SPL/FIT at 128 KiB, with the existing
root/data/boot volumes. Independent GPT and per-region hash checks pass. The
original boot script loads its files from the discovered boot partition,
and the recovered U-Boot scans bootable partitions; GPT partition 3 carries
that attribute. This supports the planned recovery boot, but the relocated
loader and eMMC cold boot remain physically untested even after the verified
write. The remaining 28.2 GiB is unallocated in this initial development
layout. To test cold boot from eMMC, first shut down Jumpdrive and remove the
microSD card; the SD still has boot priority while inserted. Preserve the SD
card as the recovery path. The initially installed default eMMC boot target
was Jumpdrive recovery; the old manual native XNU script still stops before
storage startup.

## Graphical XNU eMMC boot attempt

The user authorized an actual native boot attempt. On 25 September 2026,
Jumpdrive exposed the eMMC user area as `/dev/sdc` with 61,071,360 sectors,
and the SD LUN was empty. The host mounted its existing HFSX root and data
volumes and FAT16 `AHVBOOT` volume. Only files in the FAT volume were changed.
The source bundle, checks and readback record are private under
`work/native-physical-graphical-001/`.

The staged bundle includes the graphical 4A102 kernel, its device tree and
boot arguments, MMC2 storage, display, audio, console and timer adapters,
the NuttX physical display initializer, and the PinePhone 1.2 board DTB.
The boot arguments request a 720 × 1440 XRGB8888 scanout at `0x47c00000`.
The initializer is linked to `0x40080000`; the FAT boot copy changes only its
ARM64 Image `text_offset` field from `0x480000` to `0x80000`. That makes the
declared image base the actual DRAM base and keeps U-Boot's execution address
at `0x40080000`. The original FEL initializer remains unchanged. The
[U-Boot v2020.07 `booti_setup`](https://github.com/u-boot/u-boot/blob/v2020.07/arch/arm/lib/image.c)
and [ARM64 Image placement contract](https://github.com/torvalds/linux/blob/v5.7/Documentation/arm64/booting.rst)
support this correction.

`scripts/build_pinephone_uboot_bundle.py` validates every input hash, RAM
reservation and board DTB, then emits the private files and a standard legacy
U-Boot script. Its payload layout was checked against the known-working
Jumpdrive script. The original `/boot.scr` is preserved as
`/boot.jumpdrive.scr` on `AHVBOOT`; the new `/boot.scr` selects the native
attempt. Ten staged native files and the boot script were read back and
SHA-256 checked, then all three host mounts were unmounted. The root and data
contents, partition table, raw SPL/FIT and SD recovery card were not changed
in this step.

The same modules with a QEMU direct-kernel initializer boot reached XNU,
MMC2 root/data mounts, `launchd BOOT_TIME`, the graphics service and the
iTunes setup graphic in a 95-second local run. The exact physical initializer
in the partial QEMU PinePhone machine reached its own entry, then reported
`fb_register() failed: -1`; QEMU does not model the A64 DSI panel handoff.
Those runs do not prove the eMMC U-Boot chain or XNU on the physical phone.
The user reported seeing a color sequence and then `AARCH32 KERNEL HANDOFF`
and `ENTERING XNU` after booting without the SD card. The screen stayed on
that text for at least a minute. Those are loader messages; XNU console
output and later UI remain unconfirmed. Earlier physical RAM-only traces
reached XNU's virtual entry and platform setup but stopped around its VM
initializer; this eMMC image has no equivalent internal checkpoint, so its
exact post-handoff stop cannot be assigned from the screen alone. The display
service still targets a QEMU RAM scanout in part of its code, and touch is
absent. [Compact staging and observation record](../validation/pinephone-emmc-native-boot-attempt.json).

## Jumpdrive recovery and one native attempt

The SD card's reviewed original Jumpdrive script was preserved byte-for-byte
as `/boot.jumpdrive.scr`. A recovery-first selector now occupies the SD
`/boot.scr`; its default marker `D` runs the original Jumpdrive commands.
`scripts/build_jumpdrive_native_selector.py` constructs the selector from that
hash-checked original script and an explicit native command. It accepts `T`
for a selector dry run or `N` for one eMMC native attempt in the one-byte
`/AHVONCE.BIN` file. U-Boot writes `D` and reads it back before either
requested path, so the next reset selects Jumpdrive. The native path loads
the guarded script from eMMC partition 3, then loads the already staged XNU
bundle from that partition. A 16-second A64 watchdog is armed immediately
before `booti`; if `booti` returns, the selector disables it and falls back
to Jumpdrive. This is a bounded diagnostic, not the intended full boot policy.

On the real PinePhone, `T` was consumed and the phone returned to Jumpdrive.
The first reboot did not restore USB enumeration until the user inserted the
battery. With the battery installed, `N` was consumed; the user saw the XNU
handoff screen, and the host observed USB disconnect at 00:30:41 and
Jumpdrive re-enumeration at 00:31:11 on 25 September 2026. The marker read
back as `D`. The elapsed return is consistent with watchdog recovery, though
the host did not read the watchdog registers during that run. The screen
still provided no original XNU console text or SpringBoard. The next kernel
task remains locating the physical stop inside or around `arm_vm_init` and
getting the first kernel console callback; no more boot-chain work is needed
for that diagnosis. [Compact recovery record](../validation/pinephone-jumpdrive-native-recovery.json).
