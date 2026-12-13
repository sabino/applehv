# 39. AArch32 MMC transport and synthetic GPT reads

Active issue: AHV-020. Date: 24 September 2026. The original AArch32 guest now completes three separate 512-byte reads through the partial PinePhone QEMU machine's MMC0 model. It reads a known data sector, the primary GPT header and the first partition entry. This executes no Apple code and does not attach an XNU block device.

The source-tracked `mmc_transport.c` initializes the local 64 MiB byte-addressed synthetic SD card and separates controller operations from the diagnostic's UART, GIC and GPT checks. The probe uses its own IRQ vector, which returns to the interrupted SVC loop after each command. The previous one-shot vector parked after the first IRQ. Clang's default ARM target emitted an FP/SIMD instruction in the larger handler while the guest had not enabled that state; a diagnostic `-d int` run recorded an Undefined Instruction immediately after the first IRQ. The runner now builds AArch32 code with `-mfloat-abi=soft`; the final guest takes GIC ID 92 three times and completes all reads. The controller still relies on QEMU's simplified card and platform setup; this is not a physical A64 MMC driver.

The runner makes a sparse 64 MiB card with a protective MBR, primary and backup GPT headers and entry arrays, one synthetic partition at LBAs 2048–4095, and the known `00..ff` sector at LBA 2048. The host fixture test checks both header CRCs and the entry-array CRC. The guest checks the primary header signature, revision, geometry and header CRC, then checks the first entry's type, identity and LBA range. It does not read or verify the complete entry array or backup header. This fixture follows the [UEFI GPT layout and CRC rules](https://uefi.org/specs/UEFI/2.10/05_GUID_Partition_Table_Format.html); it contains no Apple filesystem.

The bounded positive QEMU run reported three `MMC0_IRQ_ID=0x0000005c` events, `MMC0_MISMATCH_WORDS=0`, matching `GPT_HEADER_CRC` and `GPT_COMPUTED_CRC` (`0x1b6803b5`), first partition LBA `0x800`, last LBA `0xfff`, and `A32_MMC0_GPT_PASS`. The same Image rejected three independent changed-card runs: one altered data byte produced `MMC0_FAIL_DATA`, one changed GPT-header byte produced `MMC0_FAIL_GPT_HEADER` and a CRC mismatch, and one changed entry LBA produced `MMC0_FAIL_GPT_ENTRY`. The Image and four card/UART hashes are in [the compact validation record](../validation/pinephone-a32-mmc-gpt-2026-09-24.json); full reports and QEMU logs remain under ignored `work/`.

Reproduce with a new output directory:

```sh
python3 scripts/run_pinephone_a32_mmc_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/pinephone-a32-mmc-gpt-next
```

`--corrupt-card`, `--corrupt-gpt` and `--corrupt-entry` run the three negative controls. The runner refuses to overwrite any output directory and requires ignored `work/` storage.

This validates repeated PIO reads and error detection only in local QEMU. A [later experiment](42-pinephone-mmc-persistence.md) adds writes and fresh-process persistence checks. DMA, card removal, actual A64 clock/reset programming, SDHC, MMC2 eMMC, XNU's storage ABI, IOKit partition matching, a root mount and PinePhone hardware remain untested. The next acceptance is an original A64 transport connected to the [observed 4A102 block-device ABI](38-xnu-933-storage-adapter-boundary.md), publishing a device on the synthetic card so the existing Apple partition matcher can inspect it. A successful outside-XNU GPT probe is not that acceptance.
