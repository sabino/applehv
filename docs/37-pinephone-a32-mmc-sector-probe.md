# 37. AArch32 MMC0 interrupt and sector read in QEMU

Active issue: AHV-020. Date: 24 September 2026. An original AArch32 guest program now reads a full synthetic microSD sector through the partial PinePhone QEMU machine. This executes on QEMU's Cortex-A53 model; it does not execute Apple code or run on the physical phone.

The probe reuses the existing ARM64 Image-to-AArch32 SVC handoff and exception vectors. It enables the same short-descriptor MMU mapping used by the timer probe, placing A64 UART0, MMC0 and GIC under a Device-memory virtual section at `0xf1c00000`. It checks card-present status, issues CMD0, CMD8, CMD55/ACMD41, CMD2, CMD3, CMD7 and CMD16, and then issues CMD17 for a 512-byte sector at byte offset `0x1000`. The local QEMU card has 64 MiB of sparse backing storage and a deterministic `00..ff` pattern repeated twice at that offset. This is an SDSC, byte-addressed test card; SDHC and physical-card behavior are not inferred. The command offsets and status bits are cross-checked against [Linux's Allwinner MMC host driver](https://github.com/torvalds/linux/blob/master/drivers/mmc/host/sunxi-mmc.c), while QEMU's [SD host](https://github.com/qemu/qemu/blob/master/hw/sd/allwinner-sdhost.c) and [SD card](https://github.com/qemu/qemu/blob/master/hw/sd/sd.c) sources explain the local model behavior.

The guest enables GIC SPI 60 and the controller's command interrupt before CMD17. Its IRQ vector observes GIC ID 92, then reads 128 FIFO words and checks each against the expected sector. The bounded positive run printed `MMC0_IRQ_ID=0x0000005c`, `MMC0_MISMATCH_WORDS=0`, `MMC0_DATA_STATUS=0x0000000c` and `A32_MMC0_SECTOR_PASS`. A separate bounded run changed one source-card byte; the same guest reported one mismatched word and `MMC0_FAIL_DATA`, and the runner rejected it. Both runs used the same built Image. QEMU stderr contained only the runner's termination notice; guest-error logging was not enabled in this test. The two 64 MiB card files are sparse and each occupies 4 KiB on the host. [Compact evidence](../validation/pinephone-a32-mmc-sector-2026-09-24.json) records the input and output hashes; full run reports stay under ignored `work/`.

Reproduce the positive probe with a fresh output directory:

```sh
python3 scripts/run_pinephone_a32_mmc_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-a32-mmc-next
```

This verifies one PIO read and one command interrupt in QEMU. It does not validate DMA, card removal, writes, A64 clocks/resets, real microSD timing, MMC2 eMMC or the Apple kernel's IOKit storage interface. The next acceptance is a source-tracked native A64 MMC driver boundary for XNU that publishes a block device and reads a synthetic partition header without the Samsung flash driver binding. A private 4A102 root mount is a later gate. An iPhone M68AP run remains separate from the current N45AP reference.

The [follow-up transport probe](39-pinephone-a32-mmc-gpt-transport.md) now reads a synthetic GPT header and first entry through three returning IRQs. It remains outside XNU; this chapter preserves the earlier one-sector result and its hashes.
