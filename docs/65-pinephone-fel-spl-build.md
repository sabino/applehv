# PinePhone FEL SPL build

This AHV-020 build prepares a **standalone U-Boot SPL** for the `sunxi-fel
spl` DRAM initialization step. It contains no U-Boot proper, ATF, SCP or
Apple software. The build procedure does not access a phone or storage
device. [NuttX LCD artifact preparation](64-pinephone-nuttx-lcd-build.md)
is a separate step.

## Source and build

Use the official [U-Boot v2026.01](https://github.com/u-boot/u-boot/tree/v2026.01)
release, commit `127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3`, under its
GPL-2.0-or-later license. The released `pinephone_defconfig` selects A64,
stock LPDDR3 timing, 552 MHz DRAM clock, PinePhone 1.2 device tree, and a
3 GiB maximum addressable DRAM region. The source detects each A64 DRAM rank
geometry and sums the rank sizes; the configured 3 GiB limit alone does not
prove the phone's detected capacity.

The following reproduces the local SPL-only build with host Clang, LLD and
LLVM binutils. `NO_PYTHON=1` avoids building the unrelated pylibfdt Python
module, which required unavailable host setuptools. The source checkout is
unaltered and output stays under a fresh ignored `work/` directory.

```sh
spl_work_dir="$PWD/work/pinephone-fel-spl-rebuild-001"
mkdir "$spl_work_dir"
git clone --depth 1 --branch v2026.01 --filter=blob:none \
  https://github.com/u-boot/u-boot.git "$spl_work_dir/u-boot"
test "$(git -C "$spl_work_dir/u-boot" rev-parse HEAD)" = \
  127a42c7257a6ffbbd1575ed1cbaa8f5408a44b3
cd "$spl_work_dir/u-boot"
make O=../build pinephone_defconfig > ../config.log 2>&1
make O=../build -j8 NO_PYTHON=1 CROSS_COMPILE=aarch64-none-elf- \
  CC=clang LD=ld.lld AS=clang AR=llvm-ar NM=llvm-nm \
  OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump STRIP=llvm-strip \
  CLANG_FLAGS=--target=aarch64-none-elf spl/sunxi-spl.bin \
  > ../build-spl.log 2>&1
```

The local result was `build/spl/sunxi-spl.bin`, exactly 32,768 bytes with
SHA-256 `8c8952e57a59a64d3ead4748a08fa2ddd46eb2437654446af16eefb710a89e07`.
It has `eGON.BT0` at offset 4, SPL header version 0.2, the board string
`sun50i-a64-pinephone-1.2`, a declared length of `0x8000`, and checksum
`0x757ad9d5`. Replacing the checksum field with the documented
`0x5f0a6c39` stamp and summing all 8,192 little-endian words modulo 2³²
reproduces that checksum. The raw SPL is 29,824 bytes; `mksunxiboot` adds
the eGON header and zero padding. No firmware image was appended.

The linked AArch64 ELF starts at `0x10060`. Its `sunxi_dram_init()` uses the
configured LPDDR3 path. On FEL boot, U-Boot's invalid boot-source detection
selects its board SPL loader, which calls `return_to_fel()`. Unlike the stale
[board README](https://github.com/u-boot/u-boot/blob/v2026.01/board/sunxi/README.sunxi64),
the actual v2026.01 [FEL return implementation](https://github.com/u-boot/u-boot/blob/v2026.01/arch/arm/cpu/armv8/fel_utils.S)
switches by `RMR_EL3` into AArch32, restores the saved BootROM register state,
then branches to its link register. The observed ELF contains that routine,
the board loader and `sunxi_dram_init()`; source and binary establish the
intended control flow, while physical success is a separate observation.

`CONFIG_SUNXI_NO_PMIC=y` and `CONFIG_AXP803_POWER=n` mean the SPL's optional
AXP voltage-setting block is excluded. It still programs A64 clocks and the
DRAM controller: startup initially sets CPU PLL1 to 408 MHz, configures other
clocks, then after DRAM init raises PLL1 to the configured 816 MHz when no
power failure is reported. These are physical changes when SPL executes,
despite the absence of PMIC register writes in this config. The DDR timing
source itself notes its generic values were derived by U-Boot authors from
Allwinner boot0; this repository does not copy those timing tables into its
MIT code.

The binary hash and structure were checked locally. Physical DRAM setup,
detected capacity, return to FEL, and later direct NuttX launch must be
recorded as distinct hardware observations. None is inferred from compilation.


## Physical follow-up

The exact standalone SPL above has now returned successfully on the user's
PinePhone. The returned header reports 3072 MiB and the saved/restored 4096-byte
DRAM pattern check passes. See [the hardware record](66-pinephone-physical-display-iteration.md)
for evidence and limits. This establishes this SPL/board pairing, not arbitrary
U-Boot versions or full memory reliability.

## Bounded QEMU reset-entry check

A separate QEMU reset-entry diagnostic stages a different, hash-pinned
diagnostic U-Boot SPL at its configured `0x10060` entry and starts the CPU in
EL3. It does not execute Allwinner BootROM. After the A1/A2 SRAM and
PLL6/PLL_PERIPH0 models, that guest entered DRAM PHY setup but timed out on
`PGSR_INIT_DONE`. Patch 44 now models the bounded clock/reset/PHY handshake:
the unchanged diagnostic SPL sees PGSR0 and STATR ready and enters DRAM size
detection. Flat QEMU RAM lacks the controller-dependent aliases used to
identify rank geometry, so the next probe aborts at physical `0x140000000`.
No detected capacity, U-Boot relocation, eMMC read, or full cold boot follows.
The [SPL entry record](../validation/pinephone-qemu-uboot-spl-2026-09-25.json)
and [DRAM handshake record](../validation/pinephone-qemu-dram-handshake-2026-09-25.json)
pin the two separate inputs and measured limits.
