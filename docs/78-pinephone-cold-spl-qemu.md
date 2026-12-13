# 78. PinePhone eMMC SPL in QEMU

This is the current A64/PinePhone QEMU boot path. It attaches the staged
eMMC image as a snapshot card and executes an A64 SPL from SRAM. QEMU's
loader places the SPL at `0x10000` and starts it at `0x10060`; the Allwinner
BootROM is **not** executed. This distinction matters when comparing the
run with a physical eMMC cold boot.

## Two SPL inputs

The diagnostic U-Boot SPL has SHA-256
`8515217a431cd62988d9475d615162826bb474d97dce35d634ddcba297c6a8b0`.
It matches its source-built diagnostic ELF, which lets GDB name the DRAM
probe instructions. It is **not** the SPL stored in the current eMMC image.

The image's own SPL is at byte offset `0x20000` and has SHA-256
`a1bf45474a1c5545af42eddb5b5d5cb0671eb5a43de050793b4f20b3a16f0b87`.
The image's FIT header is at `0x28000` (LBA 320). U-Boot's MMC2-high raw
sector calculation selects that address; the low-mode LBA 80 is empty.
On hardware, the BootROM sets `boot_file_head.boot_media` in SRAM. The
stored SPL has zero at byte `0x28`; injecting it directly without supplying
the BootROM value selects the wrong boot source. The diagnostic runner's
`--boot-media 0x12` changes only that byte in a private SRAM load copy and
records both hashes. The eMMC image and extracted source SPL stay unchanged.

## Reproduce the bounded run

From the repository root, with the private image and extracted 32 KiB SPL
already present:

```sh
python3 scripts/run_pinephone_cold_spl.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --spl work/qemu-emmc-original-spl-001/emmc-spl-32k.bin \
  --dtb work/jumpdrive-fel-ram-001/u-boot-diagnostic-build/arch/arm/dts/sun50i-a64-pinephone-1.2.dtb \
  --emmc work/pinephone-emmc-image-002/pinephone-standalone.img \
  --boot-media 0x12 --seconds 8 --out work/new-emmc-spl-run
```

The runner refuses block devices, uses `snapshot=on`, records input hashes,
the exact command, UART, QEMU errors, CPU registers, and sampled eMMC
size/mtime/content before and after. An observation deadline stops QEMU; it
is not evidence of a guest timeout. The first MiB check does not certify
every byte of the 31 GB file or storage durability.

## Measured frontier

With QEMU patch 45, the unchanged diagnostic SPL passed the nominal DRAM
handshake and its own geometry probe returned `0xc0000000` bytes, or 3072
MiB. The model assumes rank 0 is 2 GiB with row16/bank3/page4096 and rank 1
is 1 GiB with row15/bank3/page4096. The [original U-Boot PinePhone support
submission](https://lists.denx.de/pipermail/u-boot/2020-June/416856.html)
identifies the 2+1 GiB rank split. The physical phone's exact row/bank/page
tuple remains unmeasured. The model creates bounded aliases only while the
controller is programmed wider than its assumed ranks; it does not force a
size return or mirror the unsupported address above 4 GiB. See the [DRAM
rank record](../validation/pinephone-qemu-dram-rank-alias-2026-09-25.json).

The exact image SPL, loaded with the one BootROM media byte, subsequently
reached an unsupported A64 PIO read at `0x01c208b4` (PF_CFG0) and stopped at
EL3 exception vector `0x200`. Its 8-second run had no UART bytes and no
verified MMC2 sector read or U-Boot proper entry. The QEMU log also records
a valid 816 MHz CPUX PLL write that the current narrow model rejects; the
guest proceeded beyond that write. See the [exact-image SPL
record](../validation/pinephone-qemu-exact-emmc-spl-2026-09-25.json).

The next acceptance gates are: implement the observed PF pin configuration
and CPUX PLL setting, verify an actual MMC2 read of LBA 320 against the
unchanged FIT bytes, reach the U-Boot proper banner, and then test the
image's native boot script and XNU handoff. None of these observations yet
establish XNU userspace or a graphical session on the current cold path.
