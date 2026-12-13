# 26. Shared ARM64 boot probe for QEMU and PinePhone

Date: 24 September 2026. AHV-019, before N1. This is original diagnostic code, not XNU or an Apple bootloader.

## Local result

`platform/baremetal/arm64-boot-probe/` contains a freestanding AArch64 `Image` with the standard 64-byte Linux Image header. `scripts/run_arm64_boot_probe.py` builds it without Apple inputs and runs the resulting bytes on QEMU `virt-11.1` with a Cortex-A53 under TCG. The bootloader-style entry receives an FDT pointer in `x0`, parks secondary cores, selects the console from the root `compatible` list, and prints CPU/EL values. The binary has no external relocations; its load placement is left to the Image loader.

The executed output was:

```text
APPLEHV_ARM64_BOOT_PROBE v1
BOARD=QEMU_VIRT
CURRENT_EL=0x0000000000000008
MIDR=0x00000000410fd034
MPIDR=0x0000000080000000
FDT=0x0000000044000000
BOOT_PROBE_PASS
```

The runner checked the Image magic, text offset, declared image size and placement flag, required every serial marker once, and stopped the parked guest after three seconds. It writes source hashes, exact commands, serial output and a result record to a fresh directory. Reproduce with:

```sh
python3 scripts/run_arm64_boot_probe.py --out work/pinephone-arm64-probe-next
```

The specific first QEMU binary and record are under ignored `work/pinephone-arm64-probe-001/`. That run executed no PinePhone or Apple code. QEMU `virt` is a synthetic board with a PL011 UART; it is **not** an Allwinner A64/PinePhone machine model. The later [local QEMU contract machine](27-pinephone-qemu-platform.md) adds only UART0 and LED pins on those `virt` foundations. [QEMU Arm virt board documentation](https://www.qemu.org/docs/master/system/arm/virt.html)

## PinePhone entry path represented

The same Image recognizes `pine64,pinephone` in the root FDT and writes to the A64 UART0 at `0x01c28000`, **assuming** the board firmware has already initialized its pins, clocks and baud rate. It does not touch the PMIC, storage, display, modem or eMMC. The compatible string and UART0 enablement come from the [Linux PinePhone device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi); the register address comes from the [A64 SoC device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi). The [AArch64 boot protocol](https://docs.kernel.org/6.18/arch/arm64/booting.html) and [U-Boot `booti`](https://docs.u-boot.org/en/latest/usage/cmd/booti.html) define the intended FDT/Image handoff.

This is a *candidate* for a removable PinePhone boot test. We have not checked the user's physical board revision, current U-Boot/TF-A configuration or console availability. The existing card's `boot.scr` loads `/Image.gz`, decompresses it, loads `sun50i-a64-pinephone-1.2.dtb` and calls `booti`; its FDT root identifies `pine64,pinephone-1.2`. The probe recognizes that revision-specific compatible string. The card's real capacity is unknown and was not tested. The PinePhone cannot boot directly from a USB thumb drive. [PINE64 boot priority](https://pine64.org/documentation/PinePhone/Installation/Boot_priority/), [PINE64 serial console](https://pine64.org/documentation/PinePhone/Accessory/)

## Existing JumpDrive card staged for a physical test

The user authorized using only its existing 49 MiB FAT partition. On 24 September 2026, the checked QEMU-built probe was compressed and written as `/Image.gz` there. The original JumpDrive kernel remains on-card as `/Image.jumpdrive.gz`. `boot.scr`, the initramfs and the PinePhone 1.2 DTB were left unchanged. All four original boot files were also copied and hash-verified under ignored `work/pinephone-arm64-probe-002/jumpdrive-backup/`. The mounted files were read back, the partition was flushed and unmounted. No raw bootloader sectors, partition table, other drive or eMMC were written. [Stage record](../validation/pinephone-arm64-boot-probe-2026-09-24.json)

The old boot script contains a pre-existing `gpio set 114` command; we did not add or modify it. The user inserted the first serial-only probe and reported a steady green light with a blank display. That is consistent with the pre-existing U-Boot GPIO command and does **not** establish that the probe ran. The card's raw SPL/U-Boot was not read because raw block access was unavailable without elevation. A blank display is expected: this probe has no LCD driver.

To obtain a visible entry marker without a serial cable, the second probe revision switches PinePhone LED PD18 (green) off and PD20 (blue) on after identifying the board FDT. These are the [Linux PinePhone status-LED pins](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi). The [Allwinner A64 manual](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf) identifies PIO base `0x01c20800`, PD_CFG2 offset `0x74`, PD_DATA offset `0x7c`, and output select value 1 for PD18/PD20. The code changes only these two LED pin modes/data bits after FDT board identification; it does not program the PMIC or display. QEMU `virt` executes the new build but cannot validate the A64 LED registers.

The second Image (`SHA-256 6f2866d64b442cf21331d27c54c8316a8d82156c2dbd6bf25717f81980969f92`) was staged on the same FAT partition as `/Image.gz`, read back and unmounted. The first staged probe and all original JumpDrive boot files were backed up separately; `/Image.jumpdrive.gz` still preserves the original kernel on-card. The user then confirmed that the **blue LED works** on the PinePhone. This demonstrates execution of the Image through FDT recognition and the PD18/PD20 GPIO writes; it does not show UART output, the CPU register values, screen output or XNU boot. [LED-stage record](../validation/pinephone-led-2026-09-24.json). A serial capture at 115200n8 is still needed for CPU/EL evidence and full N1 acceptance. Remove the card and power-cycle to return to the installed eMMC OS.

The staging operation is reproducible on an **existing** reviewed JumpDrive FAT volume with `scripts/stage_pinephone_probe.py`; the first stage refuses an already staged card, while `--update` requires the exact SHA-256 of its current Image and preserves another backup. It does not build or flash a raw SD image.

## From probe to native iPhone OS

The Image header is a transport contract with U-Boot, not a claim that Apple's IPSW can be rebuilt into a PinePhone image. The native route needs a reviewed AArch32 handoff and a port of the exact kernel machine layer, including A64 memory mapping, exceptions, GIC, timer and storage, before its userspace can be packaged. Our existing [AArch32 CPU test](23-aarch32-cpu-tests.md) already exercises basic supervisor entry on QEMU's A53 model, but it uses QEMU `virt` addresses and an EL2 launcher. The next diagnostic should connect the new Image entry to that AArch32 test with board-specific UART and reservation descriptions, then run on the physical phone via a known-good removable boot medium.

A future package builder can consume *locally supplied, hashed* IPSW-derived kernel and root filesystem artifacts as immutable inputs. It must describe each transformation and keep Apple bytes outside this Git tree. It cannot simply repack the signed IPSW or use the original S5L8900 kernel unchanged as a PinePhone kernel.

## Next acceptance test

1. Capture read-only phone revision and firmware/DTB information from postmarketOS. The existing card supplies a candidate JumpDrive boot chain and a PinePhone 1.2 DTB, but its raw bootloader and real capacity are not validated. Obtain a 3.3 V PinePhone serial cable for an observable test.
2. Test the staged card without touching eMMC, or build a separately reviewed regular-file SD image from a pinned board-compatible SPL/U-Boot/TF-A bundle on known-good media. Keep eMMC untouched.
3. Capture the physical serial banner, `BOARD=PINEPHONE`, CurrentEL/MIDR/FDT, and a power-off/removal recovery boot. Only then mark N1 as reached.
4. Extend the payload with AArch32 entry, exceptions, memory mapping and timer/IRQ checks on A64; compare to the local QEMU CPU diagnostic. That is N2 work, still before XNU.

An accurate PinePhone QEMU machine would additionally require modeled A64 ROM/SPL behavior, interrupt and timer routing, UART, clocks, storage, PMIC, display and touch. Its absence does not prevent using QEMU `virt` for CPU and handoff tests or testing the actual A64 through removable media. None of the local QEMU output above is physical PinePhone evidence.

## Jumpdrive recovery restored

At the user's request, the saved `Image.jumpdrive.gz` was restored as `Image.gz` on the existing 49 MiB FAT partition. SHA-256 readback is `5edfd8b7e7e489c1a474c4fa798cc90135d6d191871b9a4868c2831644a4a89f`; the original remains on-card. Backups and a restoration record are in ignored `work/jumpdrive-restore-001/`. The partition was unmounted and the card reader powered off before removal. No raw sectors, partition table or eMMC were written. The user subsequently confirmed the Jumpdrive screen and its telnet address `172.16.42.1`; host-side USB networking and storage were subsequently established, and a read-only telnet inventory succeeded.


### Repeatable restore command

`scripts/stage_pinephone_probe.py --restore` now restores the preserved original
kernel byte-for-byte, retaining `Image.jumpdrive.gz` and backing up the current
boot files to a new host directory. It checks both supplied hashes, verifies
gzip/ARM64 magic and readback, and refuses symlinked boot files. Use hashes from
the reviewed backup records, not a guessed device name. It operates only on an
already mounted, identified boot partition; it does not unmount/eject or flash
raw sectors. This command has been exercised on synthetic temporary files only.
The physical restoration above predates this helper.

```sh
python3 scripts/stage_pinephone_probe.py --restore \
  --mount /path/to/reviewed/sd-boot-partition \
  --backup work/new-restore-backup \
  --expected-current-sha256 CURRENT_IMAGE_GZ_SHA256 \
  --expected-jumpdrive-sha256 SAVED_ORIGINAL_IMAGE_GZ_SHA256
```

### Live Jumpdrive inventory

The connected shell reports Linux 5.7.0+, PinePhone (1.2), approximately 3 GiB
physical RAM, `sun4i-drmdrmfb` at 720x1440/32bpp, XBD599/ST7703 at 55 Hz/four DSI
lanes, and AXP803. Power (`axp20x-pek`) and volume (`1c21800.lradc`) appear as
input devices; Goodix touch does not appear in this image's input list. These
are observations of Jumpdrive's Linux drivers, not our native implementation.
`reboot` is available; `kexec` is absent. No reboot has been issued.
The host automatically mounted the exported eMMC partitions read/write and
replayed the root journal before inventory; both were immediately unmounted.
No eMMC image was flashed. A captured console excerpt is retained in ignored
`work/jumpdrive-connected-inventory.txt`.
