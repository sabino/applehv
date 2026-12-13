# 36. PinePhone QEMU microSD controller contract

Active issue: AHV-020. Date: 24 September 2026. The partial PinePhone QEMU machine now exposes one existing Allwinner SD host model for the board's microSD controller. This is a storage-peripheral step, not an XNU storage driver, root mount, complete A64 machine or bootable image.

The [upstream A64 device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi) places MMC0 at `0x01c0f000` (4 KiB) on GIC SPI 60. The [PinePhone board tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi) enables MMC0 for its removable microSD, MMC1 for the RTL8723CS Wi-Fi SDIO device and MMC2 for its non-removable eight-bit eMMC. The QEMU fork already contained an Allwinner `sun5i` SD host model used by its H3 board. Local patch 19 wires that model to the contract machine at the A64 MMC0 address, connects its interrupt to the inherited GICv2 at SPI 60, and attaches a supplied `-drive if=sd` card. It overlays the inherited `virt` pflash window, like the existing A64 UART and GIC aliases. Reusing the model is a *register-path hypothesis*; A64-specific clock/reset, card-detect GPIO, timing and DMA behavior require further validation. MMC1 and MMC2 are not modeled here.

The expanded synthetic QTest creates a disposable sparse 64 MiB SD card. It checks MMC0 reset and card-present state, sends CMD0, observes command completion and masked interrupt status, confirms GIC ID 92 (SPI 60) pending, and clears the command interrupt. All 13 observations pass. The pre-existing original ARM64 boot Image still prints `BOOT_PROBE_PASS` with the selected PinePhone 1.2 DTB and blue LED result after this QEMU change. Neither check reads filesystem sectors or executes XNU. [Compact evidence](../validation/pinephone-qemu-mmc0-2026-09-24.json) records the local QEMU revision and binary hashes. The QEMU source change is a [replayable patch](../integrations/qemu-ios/patches/0019-Expose-A64-MMC0-SD-host-on-PinePhone-contract-machine.patch), with its tree hash in the [source lock](../integrations/sources.json).

Recheck the synthetic contract with:

```sh
python3 scripts/check_qemu_pinephone_contract.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64
```

The next acceptance is an original CPU-side MMC probe that reads a known sector from a disposable card and verifies the IRQ/data path. Only then should an A64 MMC driver be connected to XNU's existing block-storage interface. A native board description must avoid binding the old Samsung flash driver. The later eMMC image requires a separate MMC2 model, board boot chain, root mount, display/touch and physical removable-media validation before any eMMC write.

The [AArch32 sector probe](37-pinephone-a32-mmc-sector-probe.md) now meets that CPU-side read/IRQ acceptance in QEMU, including a corrupted-card negative control. The XNU adapter and later gates remain open.

Later work adds distinct MMC2/eMMC without replacing this MMC0/SD route;
see the [current MMC2 contract](76-pinephone-mmc2-emmc.md). The physical eMMC
user area has also been written and read back through Jumpdrive, as recorded
in the [installation chapter](75-pinephone-emmc-preparation.md). Neither result
establishes a native XNU boot from eMMC.
