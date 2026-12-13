# PinePhone NuttX LCD diagnostic build

This chapter records the reproducible build for the physical display
diagnostic in AHV-020. The pinned
Apache NuttX `pinephone:lcd` configuration registers `/dev/fb0` and calls its
blue/green/red test pattern from board bringup. It is separate from the native
XNU port. The build procedure only creates files in a fresh ignored `work/`
directory; controlled physical execution and its results are recorded
separately in [the physical iteration log](66-pinephone-physical-display-iteration.md).

The upstream [PinePhone board documentation](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/Documentation/platforms/arm64/a64/boards/pinephone/index.rst)
describes the `Image.gz` boot artifact. The [pinned board bringup](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_bringup.c)
contains the framebuffer registration and pattern call. Panel, DSI, D-PHY,
TCON, display engine and PMIC sources are inventoried in [the display source
map](56-pinephone-display-source-map.md).

## Exact inputs and licenses

| Input | Pin or checksum | License and use |
| --- | --- | --- |
| [Apache NuttX](https://github.com/apache/nuttx) | `026f77d940524addbd4b2b278f23765f3e45dd82` | Apache-2.0; keep its `LICENSE` and `NOTICE` in the local checkout. |
| [NuttX apps](https://github.com/apache/nuttx-apps) | `c78e4d69eadf15376b05877db36bd2f63dc3b8a6` | Apache-2.0; keep its `LICENSE` and `NOTICE`. |
| [kconfig-frontends](https://github.com/patacongo/tools/tree/9484147c12d051014f854852d59c21d75a9616bd/kconfig-frontends) | `9484147c12d051014f854852d59c21d75a9616bd` | GPLv2 host build tool; not incorporated into the image. |
| [GNU gperf 3.1](https://ftp.gnu.org/gnu/gperf/gperf-3.1.tar.gz) | SHA-256 `588546b945bba4b70b6a3a616e80b4ab466e3f33024a352fc2198112cdbb3ae2` | GPLv3 host build tool; not incorporated into the image. |

The tested host had Clang, LLD, LLVM binutils, GNU make, Autoconf, Automake,
Libtool, Python 3, curl and gzip. The following commands assume the current
directory is the repository root and `work/` exists. Choose a fresh output
name; no prior build is overwritten.

```sh
lcd_work_dir="$PWD/work/nuttx-pinephone-lcd-rebuild-001"
mkdir "$lcd_work_dir"
git clone --filter=blob:none https://github.com/apache/nuttx.git "$lcd_work_dir/nuttx"
git -C "$lcd_work_dir/nuttx" checkout 026f77d940524addbd4b2b278f23765f3e45dd82
git clone --filter=blob:none https://github.com/apache/nuttx-apps.git "$lcd_work_dir/apps"
git -C "$lcd_work_dir/apps" checkout c78e4d69eadf15376b05877db36bd2f63dc3b8a6
git clone --filter=blob:none --sparse https://github.com/patacongo/tools.git "$lcd_work_dir/tools-src"
git -C "$lcd_work_dir/tools-src" checkout 9484147c12d051014f854852d59c21d75a9616bd
git -C "$lcd_work_dir/tools-src" sparse-checkout set kconfig-frontends
curl -fL https://ftp.gnu.org/gnu/gperf/gperf-3.1.tar.gz -o "$lcd_work_dir/gperf-3.1.tar.gz"
printf '%s  %s\n' 588546b945bba4b70b6a3a616e80b4ab466e3f33024a352fc2198112cdbb3ae2 "$lcd_work_dir/gperf-3.1.tar.gz" | sha256sum -c -
tar -xzf "$lcd_work_dir/gperf-3.1.tar.gz" -C "$lcd_work_dir"
mkdir "$lcd_work_dir/host"
(
  cd "$lcd_work_dir/gperf-3.1"
  ./configure --prefix="$lcd_work_dir/host"
  make -j8
  make install
)
(
  cd "$lcd_work_dir/tools-src/kconfig-frontends"
  autoreconf -fi
  ./configure --prefix="$lcd_work_dir/host" --disable-mconf --disable-nconf --disable-gconf --disable-qconf
  make -j8
  make install
)
export PATH="$lcd_work_dir/host/bin:$PATH"
cd "$lcd_work_dir/nuttx"
./tools/configure.sh -l pinephone:lcd
kconfig-tweak --disable ARM64_TOOLCHAIN_GNU_EABI --enable ARM64_TOOLCHAIN_CLANG
kconfig-tweak --disable LIBM_TOOLCHAIN --enable LIBM_NONE
make olddefconfig
python3 - <<'PY'
from pathlib import Path
p = Path('arch/arm64/src/Toolchain.defs')
s = p.read_text()
old = 'ifeq ($(CONFIG_ARM_TOOLCHAIN_CLANG),y)\n  ARCHCPUFLAGS += --target=aarch64-none-elf\nendif'
new = 'ifeq ($(CONFIG_ARCH_TOOLCHAIN_CLANG),y)\n  ARCHCPUFLAGS += --target=aarch64-none-elf\nendif'
assert s.count(old) == 1
p.write_text(s.replace(old, new, 1))
PY
make -j8 > "$lcd_work_dir/build.log" 2>&1
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image.gz"
cd -
python3 scripts/check_pinephone_nuttx_lcd_image.py \
  --raw "$lcd_work_dir/nuttx/nuttx.bin" \
  --gzip "$lcd_work_dir/Image.gz" \
  --elf "$lcd_work_dir/nuttx/nuttx" \
  --out "$lcd_work_dir/image-validation.json"
```

The one-line change in the isolated NuttX checkout corrects its ARM64
Makefile's Clang condition: the configured symbol is
`CONFIG_ARCH_TOOLCHAIN_CLANG`, whereas the pinned file checks
`CONFIG_ARM_TOOLCHAIN_CLANG` before adding `--target=aarch64-none-elf`.
Without it, host Clang rejects `-march=armv8-a`. `CONFIG_LIBM_NONE=y` avoids
depending on an absent bare-metal toolchain `math.h`; the LCD test pattern
does not require libm. Neither change is made to this repository's NuttX
source, and neither is a claim of upstream validation.

## Direct FEL variant without ATF

The build above matches the normal U-Boot handoff. A direct FEL launch uses
`reset64` after a separate SPL has initialized DRAM, with no ARM Trusted
Firmware (ATF) providing PSCI. The pinned A64 `arm64_chip_boot()` calls
`arm64_psci_init("smc")` when `CONFIG_ARM64_PSCI=y`; that function issues a
PSCI version SMC during startup. For a direct launch, turn PSCI off in a
separate build. The board reset option also needs to be off because its
implementation calls `up_systemreset()` from the excluded PSCI object.

Starting from a fresh build directory created above, apply both settings
*before* `make -j8` and name the output separately:

```sh
kconfig-tweak --disable ARM64_PSCI --disable BOARDCTL_RESET
make olddefconfig
grep -E 'ARM64_PSCI|BOARDCTL_RESET' .config
make -j8 > "$lcd_work_dir/fel-build.log" 2>&1
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-no-psci.gz"
```

The original tested U-Boot-style artifact was preserved before the local
direct-FEL rebuild. The direct variant passed the Image checker with raw
SHA-256 `e262abf42d200e9078427173faa84ef4503eab0f9857fa986f6b7a89c174c145`
and gzip SHA-256 `8b8316dfadb7edb39b21cc5788438a148fe17bb4731c3255c44c2e925c8a8dba`.
Its ELF entry is `0x40080000`; the Image header offset, extent and flags are
unchanged. These hashes are observations of the local build, not host-wide
reproducibility guarantees.

The pinned `arm64_head.S` accepts a raw AArch64 entry with MMU and data cache
off, sets its own stack and BSS, and moves from EL3 through EL2 to the
configured EL1. Its FDT argument is reserved for future use. The build is
single-core and has no early-print option. `a64_serial.c` explicitly assumes
that U-Boot has already set UART0 clocks and pin mux; it does not initialize
those for UART0 itself. Thus serial output after `reset64` is uncertain even
though `/dev/console` targets UART0 at 115200. `CONFIG_RAMLOG=y` is set, but
`CONFIG_RAMLOG_SYSLOG=n`, so this build has no established externally readable
boot log after FEL USB is relinquished. The visual test pattern is the first
direct-FEL observation to verify.

## Direct FEL variant that initializes UART0

The separate original [UART0 patch](../integrations/nuttx/patches/0001-Initialize-PinePhone-UART0-for-direct-FEL-entry.patch)
adds the missing console clock, reset and PB8/PB9 pin initialization before
`a64_uart_setup()`. It calls NuttX's existing `a64_uart_init()` and follows
the pinned PinePhone UART0 pin function. The patch applies to the pinned
Apache-2.0 NuttX source and retains that source's Apache-2.0 license. It is
intended for direct FEL entry after SPL initializes DRAM; it has not been
validated through a serial cable on the phone.

Keep the no-PSCI artifact above immutable. In a **new** checkout and output
directory, perform the source, host-tool, configuration, Clang-condition and
`LIBM_NONE` steps above, but apply the patch before compiling. From the
repository root, save its path as `repo_root="$PWD"`; then run these commands
inside the fresh NuttX checkout after `./tools/configure.sh -l pinephone:lcd`:

```sh
kconfig-tweak --disable ARM64_TOOLCHAIN_GNU_EABI --enable ARM64_TOOLCHAIN_CLANG
kconfig-tweak --disable LIBM_TOOLCHAIN --enable LIBM_NONE
kconfig-tweak --disable ARM64_PSCI --disable BOARDCTL_RESET
make olddefconfig
python3 - <<'PY'
from pathlib import Path
p = Path('arch/arm64/src/Toolchain.defs')
s = p.read_text()
old = 'ifeq ($(CONFIG_ARM_TOOLCHAIN_CLANG),y)\n  ARCHCPUFLAGS += --target=aarch64-none-elf\nendif'
new = 'ifeq ($(CONFIG_ARCH_TOOLCHAIN_CLANG),y)\n  ARCHCPUFLAGS += --target=aarch64-none-elf\nendif'
assert s.count(old) == 1
p.write_text(s.replace(old, new, 1))
PY
git apply --check "$repo_root/integrations/nuttx/patches/0001-Initialize-PinePhone-UART0-for-direct-FEL-entry.patch"
git apply "$repo_root/integrations/nuttx/patches/0001-Initialize-PinePhone-UART0-for-direct-FEL-entry.patch"
make -j8 > "$lcd_work_dir/fel-uart0-build.log" 2>&1
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0.gz"
cd "$repo_root"
python3 scripts/check_pinephone_nuttx_lcd_image.py \
  --raw "$lcd_work_dir/nuttx/nuttx.bin" \
  --gzip "$lcd_work_dir/Image-fel-uart0.gz" \
  --elf "$lcd_work_dir/nuttx/nuttx" \
  --out "$lcd_work_dir/image-fel-uart0-validation.json"
```

The tested local UART0 variant is preserved at
`work/nuttx-pinephone-lcd-uart-001/Image-fel-uart0.gz`. It passed the Image
checker; its raw image is 10,123,040 bytes with SHA-256
`3a5dfcce9b5e55e68ab813045506adff29c77170b906819a45d9a1969b94c810`.
The compressed file SHA-256 is
`2c788037797426de649886d5492d27af686948c5e8f37839eaa503c8de907477`.
Those hashes identify this local artifact; they are not hardware test results.

## Retained SRAM boot trace variant

For the bounded direct FEL diagnosis, apply the separate original [SRAM trace
patch](../integrations/nuttx/patches/0002-Trace-direct-FEL-boot-in-retained-SRAM.patch)
**after** the UART0 patch, in a fresh checkout using the same no-PSCI config
and Clang fix. The patch is Apache-2.0 source for this isolated NuttX
diagnostic. It writes a 4 KiB journal at A64 SRAM physical `0x28000`, which
was separately measured to survive a guarded watchdog reset. Its first entry
is written at `real_start`; later entries mark data setup, EL1 entry, MMU and
UART initialization, board bringup, framebuffer registration and the test
pattern. `up_putc()` records each byte before waiting for UART readiness.
The record ring can wrap; its header retains the latest stage. The host
decoder checks each record's sequence and commit word before reporting it.

Preserve both prior image variants. With the fresh UART0 source patched and
configured as in the preceding section, apply the trace patch before
`make -j8`:

```sh
git apply --check "$repo_root/integrations/nuttx/patches/0002-Trace-direct-FEL-boot-in-retained-SRAM.patch"
git apply "$repo_root/integrations/nuttx/patches/0002-Trace-direct-FEL-boot-in-retained-SRAM.patch"
make -j8 > "$lcd_work_dir/fel-trace-build.log" 2>&1
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-trace.gz"
cd "$repo_root"
python3 scripts/check_pinephone_nuttx_lcd_image.py \
  --raw "$lcd_work_dir/nuttx/nuttx.bin" \
  --gzip "$lcd_work_dir/Image-fel-uart0-trace.gz" \
  --elf "$lcd_work_dir/nuttx/nuttx" \
  --out "$lcd_work_dir/image-fel-trace-validation.json"
```

The original wrapping trace image is archived at
`work/nuttx-pinephone-lcd-trace-001/wrap-archive/nuttx.bin`, 10,127,136 bytes,
SHA-256 `806bd69fcffa1242d9944a8de11d55f2a34d79e84f06233e3f4ac92ccd1227b1`.
Its compressed copy has SHA-256
`956635740419d3b5ccc506eab54e5129e3e04b8b13d17e8b695bcf2cd3480f5d`.
The Image checker passed with entry `0x40080000`, header offset `0x480000`,
size `0x9a9000`, and flags `0xa`. These are build observations. A dark panel
in the earlier uninstrumented run does not by itself establish the failure
stage.

The first physical journal showed `next_seq=2074`, `latest_stage=9` and a
panic register dump, but its 508-record ring had overwritten the first boot
messages. The separate [first-window patch](../integrations/nuttx/patches/0003-Retain-first-508-FEL-boot-records.patch)
applies **after** patches 0001 and 0002. It stops recording when 508 entries
are committed while still updating `latest_stage`; `next_seq` remains 508 and
`wrap_count` is 1 at the capacity boundary even though no record is
overwritten. Apply it in the isolated trace build and rebuild to a new output
name:

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0003-Retain-first-508-FEL-boot-records.patch"
git apply "$repo_root/integrations/nuttx/patches/0003-Retain-first-508-FEL-boot-records.patch"
make -j8 > "$lcd_work_dir/fel-first-window-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-first-window.bin"
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-first-window.gz"
```

The resulting preserved raw image is
`work/nuttx-pinephone-lcd-trace-001/Image-fel-uart0-first-window.bin`, SHA-256
`667f989a8ff2b49045d19a31e31f42b224af90276c896922df6d3f113cb0bcae`.
The compressed copy SHA-256 is
`10ca7c3b7c9646c881c5281962206f2b50db73dffde147eafb22acb3fb5721e7`.
It passed the same Image checker. The first-window image has now run on the phone: it captures the
zero-frequency timer assertion documented in [chapter 67](67-pinephone-sram-boot-log.md).

The pinned PinePhone U-Boot SPL config specifies
`CONFIG_COUNTER_FREQUENCY=24000000`; its AArch64 `start.S` writes that value
at the highest exception level. Direct FEL entry skips U-Boot proper. The
separate [counter-frequency patch](../integrations/nuttx/patches/0004-Initialize-A64-CNTFRQ-at-direct-FEL-EL3-entry.patch)
writes 24 MHz to `CNTFRQ_EL0` from NuttX `arm64_el_init()` at EL3 and executes
an ISB. It preserves the timer assertion. This addresses the captured timer
startup failure; LCD success still requires a physical result.

Apply patch 0004 after patches 0001–0003 in the isolated checkout and rebuild
to a distinct artifact:

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0004-Initialize-A64-CNTFRQ-at-direct-FEL-EL3-entry.patch"
git apply "$repo_root/integrations/nuttx/patches/0004-Initialize-A64-CNTFRQ-at-direct-FEL-EL3-entry.patch"
make -j8 > "$lcd_work_dir/fel-cntfrq-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-cntfrq.bin"
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-cntfrq.gz"
```

The local raw image passed the Image checker. It is 10,127,136 bytes with
SHA-256 `b46e347792ea4412c52b867194a4eacdfd99954402dd057f5c7b1a8e350d83e6`;
the compressed SHA-256 is
`25cdbd2f500b5987827fac9e1942cb3de37f1353b686e31c0a509dfd952fb260`.

The guarded physical run of that image reached stage 12 (`fb_register`
entry), where its SRAM journal stopped, and illuminated a blank panel. It
did not return from `fb_register` or reach the RGB pattern. The separate
[framebuffer-stage patch](../integrations/nuttx/patches/0005-Trace-PinePhone-framebuffer-initialization-stages.patch)
marks each call inside `up_fbinitialize()` and records its return status:
backlight, TCON0, reset low, PMIC, the first delay, DSI, D-PHY, reset high,
the second delay, ST7703, DSI start, display engine, final delay and render.
The patch changes no hardware operations or error handling.

Apply patch 0005 after patches 0001–0004 in the isolated checkout and rebuild
to another preserved image:

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0005-Trace-PinePhone-framebuffer-initialization-stages.patch"
git apply "$repo_root/integrations/nuttx/patches/0005-Trace-PinePhone-framebuffer-initialization-stages.patch"
make -j8 > "$lcd_work_dir/fel-fbtrace-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-fbtrace.bin"
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-fbtrace.gz"
```

The local raw image passed the Image checker. Its SHA-256 is
`a713a0bd28591c8166d977ddb9303aa7473d80ca16ac14df74614212c15f1612`;
the compressed SHA-256 is
`b50c0deda5fea1ba0d18ca5e53ae4ddbf07b4d836b5d073189a1f2bf20601f71`.

The guarded framebuffer-stage run recorded backlight success and stage 18,
entering TCON0 initialization, but no stage 19. The pinned TCON0 code then
wrote only bit 3 to the shared CCU bus gate and reset registers, clearing
other clients' bits. In particular, bit 0 of the reset register belongs to
the video engine associated with SRAM C; clearing it can interrupt the
retained SRAM journal itself. Stage 18 therefore establishes entry into
TCON0, but does not alone prove TCON0 stalled. The [shared-CCU preservation
patch](../integrations/nuttx/patches/0006-Preserve-A64-shared-CCU-bits-when-enabling-TCON0.patch)
sets only TCON0 bit 3 in those two registers through masked read-modify-write.
The MIPI DSI and display engine drivers already use masked operations on
these shared bus registers.

Apply patch 0006 after patches 0001–0005 in the isolated checkout and rebuild
to a distinct artifact:

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0006-Preserve-A64-shared-CCU-bits-when-enabling-TCON0.patch"
git apply "$repo_root/integrations/nuttx/patches/0006-Preserve-A64-shared-CCU-bits-when-enabling-TCON0.patch"
make -j8 > "$lcd_work_dir/fel-tcon-preserve-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-tcon-preserve.bin"
gzip -n -9 -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-tcon-preserve.gz"
```

The local raw image passed the Image checker. Its SHA-256 is
`699ae69bf9e37ff34c35530dd971513da3f0415b9e059cc88bcd1544a4fd0585`;
the compressed SHA-256 is
`74ff9925c6737d3610c9b8fbf6b76ffffe7df95fa21cb0a4133b99c9cb196665`.

## Direct-FEL RSB and AXP803 gate

The next guarded physical run showed TCON0 completion, then PMIC initialization
returned `-1` before display registration. The standalone SPL is configured
with `CONFIG_SUNXI_NO_PMIC=y`, and pinned NuttX's RSB driver previously only
offered byte reads and writes. The
[RSB initialization patch](../integrations/nuttx/patches/0007-Initialize-A64-RSB-and-verify-AXP803-before-display-rails.patch)
enables the A64 R_PIO and RSB APB0 gates/resets using masked writes, selects
PL0/PL1 RSB function 2, sets 3 MHz bus timing from the 24 MHz oscillator,
enters RSB device mode, and assigns AXP803 hardware address `0x3a3` to
runtime address `0x2d`. It then reads PMIC chip ID register `0x03` and
requires `(id & 0xcf) == 0x41` before NuttX's existing rail writes. Journal
stages 44–48 and status records distinguish setup, bus read, and identity
failure. The patch also suppresses the test pattern when `fb_register` fails.

The register sequence and identity test were derived from pinned U-Boot
v2026.01 [RSB driver](https://github.com/u-boot/u-boot/blob/v2026.01/drivers/i2c/sun8i_rsb.c),
[PMIC bus setup](https://github.com/u-boot/u-boot/blob/v2026.01/arch/arm/mach-sunxi/pmic_bus.c),
and [AXP SPL check](https://github.com/u-boot/u-boot/blob/v2026.01/drivers/power/axp_spl.c).
No U-Boot source was copied into the Apache-licensed diagnostic. The existing
NuttX voltage targets match the PinePhone 1.2 device tree: DLDO1 at 3.3 V
supplies DSI, DLDO2 at 1.8 V supplies panel I/O, and LDO_IO0 at 3.3 V
supplies panel and backlight power. This check does not prove those rails
were enabled by the diagnostic; that remains a physical test.

Display-engine setup can transfer SRAM C ownership away from the CPU. The
[A1 journal patch](../integrations/nuttx/patches/0008-Move-FEL-journal-to-retained-SRAM-A1.patch)
moves all three assembly references and the C journal base from `0x28000` to
`0x12000`. A separate guarded watchdog/FEL test confirmed 4 KiB at
`0x12000` survived and the original SRAM bytes were restored; see
`work/pinephone-sram-a1-retention-001/report.json`. The journal schema is
unchanged.

Apply patches 0007–0008 after patches 0001–0006 in the isolated checkout:

```sh
cd "$lcd_work_dir/nuttx"
for patch in \
  0007-Initialize-A64-RSB-and-verify-AXP803-before-display-rails.patch \
  0008-Move-FEL-journal-to-retained-SRAM-A1.patch
do
  git apply --check "$repo_root/integrations/nuttx/patches/$patch"
  git apply "$repo_root/integrations/nuttx/patches/$patch"
done
make -j8 > "$lcd_work_dir/fel-rsb-a1-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-rsb-a1.bin"
gzip -n -c nuttx.bin > "$lcd_work_dir/Image-fel-uart0-rsb-a1.bin.gz"
```

The local artifact passed the Image checker: raw SHA-256
`1f6fb8c9f6c205e1d7add8a7aa140fcb1114d1f8d9fedf8293ae7c61a6d08383`,
10,131,232 bytes, and deterministic gzip SHA-256
`2c8bee3227be1ffe67364dbb1a224abf69fd1b05b3a32146a768b23a66215c63`.
Its entry is `0x40080000`, text offset `0x480000`, image size
`0x9aa000`, and flags `0xa`. This is a build check; no physical execution of
this specific artifact had occurred when it was produced.

## Display PLL readback diagnostic

The guarded A1 run completed RSB setup, read AXP803 chip ID `0x51`
(`0x51 & 0xcf == 0x41`), and completed PMIC, MIPI DSI, D-PHY, ST7703, and
DSI start calls. `a64_de_init` returned `-1`, and `fb_register` likewise
failed; the guarded pattern was correctly skipped. In pinned NuttX,
`a64_de_init` has only one failure return: its 100 ms poll for PLL_DE lock
at CCU offset `0x48`. The programmed factor, divider, integer-mode and
enable bits match pinned U-Boot v2026.01 `clock_set_pll10`; a register
change is not justified by this result alone.

The [PLL readback patch](../integrations/nuttx/patches/0009-Trace-A64-display-PLL-before-and-after-lock-wait.patch)
records the low and high 16-bit halves of that register immediately before
the write (stage 49), after the write (stage 50), and after the bounded wait
(stage 51). Each stage is followed by two signed-status records interpreted
as unsigned 16-bit halves. It leaves clock programming unchanged.

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0009-Trace-A64-display-PLL-before-and-after-lock-wait.patch"
git apply "$repo_root/integrations/nuttx/patches/0009-Trace-A64-display-PLL-before-and-after-lock-wait.patch"
make -j8 > "$lcd_work_dir/fel-de-pll-trace-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-de-pll-trace.bin"
```

The local artifact passed the Image checker. Raw SHA-256 is
`0274cc15138ea0a8afde5f8e9a3868ac24af3262172d37c9c81e6839d45df7fb`,
10,131,232 bytes. This artifact had not yet been physically executed when
it was built.

## EL3 CCU clock access for the direct-FEL path

The physical PLL readback showed zero at CCU `0x01c20048` before the write,
immediately after it, and at timeout. A FEL read after reset saw a nonzero
reset value at the same physical address. A separate FEL read found the A64
CCU security switch at `0x01c202f0` equal to zero. Those observations
support a missing EL3 security handoff rather than an incorrect PLL factor.

Trusted Firmware-A's [A64 register header](https://github.com/ARM-software/arm-trusted-firmware/blob/master/plat/allwinner/sun50i_a64/include/sunxi_ccu.h)
locates the CCU security switch at base plus `0x02f0`. Its
[Allwinner security setup](https://github.com/ARM-software/arm-trusted-firmware/blob/master/plat/allwinner/common/sunxi_security.c)
publishes the MBUS, bus-clock, and PLL register classes to nonsecure code
with value `0x7`. The
[EL3 CCU patch](../integrations/nuttx/patches/0010-Publish-A64-CCU-clock-classes-to-nonsecure-EL1.patch)
does a masked read-modify-write of those three bits in direct-FEL
`arm64_el_init` before switching to nonsecure EL1. It records switch
readback before (stage 52) and after (stage 53), each as low/high 16-bit
status words. It retains the PLL samples and does not change SPC or DMA
security.

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0010-Publish-A64-CCU-clock-classes-to-nonsecure-EL1.patch"
git apply "$repo_root/integrations/nuttx/patches/0010-Publish-A64-CCU-clock-classes-to-nonsecure-EL1.patch"
make -j8 > "$lcd_work_dir/fel-ccu-el3-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-ccu-el3.bin"
```

The local image checker passed. Raw SHA-256 is
`711eab59508551314de58737f474a94bce865d205d89dba1526bbde61bd78dce`,
10,131,232 bytes. The original assembly journal writer for EL1 stage 3
then overwrote the EL3 events and reset `next_seq` to 3. This does not
undo the CCU write, but stages 52/53 cannot be recovered from that image.
The [stage append patch](../integrations/nuttx/patches/0011-Append-EL1-stage-after-EL3-boottrace-events.patch)
uses the current journal sequence and a capacity check, preserving EL3
events before marking EL1 entry. It makes no display or clock change.

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0011-Append-EL1-stage-after-EL3-boottrace-events.patch"
git apply "$repo_root/integrations/nuttx/patches/0011-Append-EL1-stage-after-EL3-boottrace-events.patch"
make -j8 > "$lcd_work_dir/fel-ccu-el3-append-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-ccu-el3-append.bin"
```

The append sequence clears the record commit, writes its payload, commits
after a barrier, then publishes `next_seq` after a second barrier. The
intermediate build before that ordering fix is preserved separately under
`work/nuttx-pinephone-lcd-trace-001`; the source patch above contains the
corrected sequence.

## Display-state readback diagnostic

The guarded CCU handoff run then read PLL_DE as `0x03006207` before
programming, `0x81001701` immediately afterward, and `0x91001701` after
lock. DE initialization, framebuffer rendering and registration, and test
pattern execution all returned success; the observed phone screen remained
dark. These readbacks establish the clock permission fix, not visible output.

The [display-state patch](../integrations/nuttx/patches/0012-Trace-A64-backlight-scanout-and-buffer-state.patch)
records R_PRCM APB0 gate/reset and PL10 mux before backlight setup; PL10 mux,
R_PWM control and period immediately after; then PL10, R_PWM, PH10, TCON,
DE mixer, UI framebuffer address, and backing-buffer pixel samples after the
pattern. Stages 54–70 each have two following 16-bit status halves. This
keeps the next physical run read-only with respect to display programming.

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0012-Trace-A64-backlight-scanout-and-buffer-state.patch"
git apply "$repo_root/integrations/nuttx/patches/0012-Trace-A64-backlight-scanout-and-buffer-state.patch"
make -j8 > "$lcd_work_dir/fel-display-state-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-display-state.bin"
```

The local image checker passed. Raw SHA-256 is
`8e1220968f8dde3384faf25a3b5b80e5fd14d929f9274d2cdfc3a7ed0f3ac5e0`,
10,131,232 bytes. The physical result is pending.

## R_PIO backlight clock order

The physical display-state run showed R_PRCM APB0 gate `0x80` and reset
`0x00` before the backlight call. PL10's mux read `0x77777` both before and
after that call, and remained so at the final sample; its two-bit PWM control
and period registers were programmed, while PH10 enable output was high.
TCON and DE mixer controls were enabled and the DE UI base matched the
framebuffer pointer, which held the expected test colors. In the direct-FEL
path, R_PIO is first ungated in PMIC/RSB initialization **after** PL10 setup.
The PL10 write therefore had no visible register effect despite the
backlight routine returning success.

The [R_PIO order patch](../integrations/nuttx/patches/0013-Enable-A64-RPIO-before-PL10-backlight-setup.patch)
sets only R_PRCM APB0 gate and reset bit 0 using masked writes before
configuring PL10 for PWM. It retains the later RSB setup and display
readbacks. It does not change PWM duty, PMIC rails, DE setup, or framebuffer
cache policy.

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0013-Enable-A64-RPIO-before-PL10-backlight-setup.patch"
git apply "$repo_root/integrations/nuttx/patches/0013-Enable-A64-RPIO-before-PL10-backlight-setup.patch"
make -j8 > "$lcd_work_dir/fel-rpio-backlight-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-rpio-backlight.bin"
```

The local image checker passed. Raw SHA-256 is
`6396399df575c5b77910fefc6b3e4a6bd29b038f4ba57058501c45eb129949f6`,
10,131,232 bytes. In the guarded physical run, PL10's mux changed from
`0x77777` to `0x77277` (function 2), framebuffer registration and rendering
returned zero, and journal stage 15 confirmed test-pattern completion. Camera
frame 032 in `work/pinephone-lcd-physical-012` shows the actual RGB bands,
white overlay, and green circle on the PinePhone panel. This verifies the
standalone NuttX display diagnostic on that phone and boot path; it does not
establish native XNU display integration. The current source does not clean
the cacheable framebuffer ranges after writes, so cache coherency remains a
separate follow-up correctness issue rather than the blocker to this
observed pattern.

## Text on the physical panel

The next diagnostic uses the
[original framebuffer console](../platform/common/framebuffer-console/framebuffer_console.h)
to display measured NuttX direct-FEL checkpoints. The
[integration patch](../integrations/nuttx/patches/0014-Show-measured-NuttX-display-status-on-panel.patch)
retains the validated LCD initialization and color pattern. After a 700 ms
pattern interval, it writes eight status frames at 900 ms intervals. Each
frame says `NUTTX A64 / DIRECT FEL` and increments `FRAME 1 / 8` through
`FRAME 8 / 8`; it does not claim to boot XNU. Journal stage 71 starts the
sequence, each successful frame emits its number as a status record after
cache cleaning, and stage 72 marks completion.

The base UI buffer receives text in XRGB8888 with an opaque high byte. Both
ARGB overlay buffers are cleared to transparent. All three cacheable DRAM
buffers are cleaned to the point of coherency after the pattern and every
text update, before the display engine's DMA read. The renderer has no
allocation or OS dependency and remains under its own MIT SPDX header when
copied into the isolated Apache NuttX checkout.

After patches 0001–0013, copy the two original renderer files without
overwriting an existing checkout file, then apply patch 0014:

```sh
board_src="$lcd_work_dir/nuttx/boards/arm64/a64/pinephone/src"
renderer_src="$repo_root/platform/common/framebuffer-console"
for file in framebuffer_console.c framebuffer_console.h
do
  test ! -e "$board_src/$file" && test ! -L "$board_src/$file" || exit 1
  cp "$renderer_src/$file" "$board_src/$file"
done
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0014-Show-measured-NuttX-display-status-on-panel.patch"
git apply "$repo_root/integrations/nuttx/patches/0014-Show-measured-NuttX-display-status-on-panel.patch"
make -j8 > "$lcd_work_dir/fel-text-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-text.bin"
```

The copied renderer source hashes are
`ffae7f2a9e5c80c583d3941ce2a4638d4b4bd9311b34fa78af66018187ecfed1`
for C and
`12d46e9e8424e67be0ad749a9415130a8506ec022d3921a6e9e7b493224ff24d`
for the header. The local Image checker passed: raw SHA-256
`f925dd8881dc32d94315ac4f09abaf4e6afb13167fbc34a5b78403417eb5d9e1`,
10,135,328 bytes, entry `0x40080000`, text offset `0x480000`, image size
`0x9ab000`, flags `0xa`. Guarded physical run 013 recorded stage 71,
status frames 1–8, and stage 72. Its camera frames 016, 032 and 048 show
readable changing frame numbers on the actual panel. Some adjacent status
rows visually crowded one another.

The [spacing patch](../integrations/nuttx/patches/0015-Space-NuttX-display-diagnostic-text.patch)
adds one character cell of left margin and a blank row between the title
and status lines. Its longest line uses 29 of 30 columns at the unchanged
scale of 4; it changes no clock, panel, overlay, cache, or timing behavior.
Apply it after patch 0014:

```sh
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0015-Space-NuttX-display-diagnostic-text.patch"
git apply "$repo_root/integrations/nuttx/patches/0015-Space-NuttX-display-diagnostic-text.patch"
make -j8 > "$lcd_work_dir/fel-text-spaced-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-uart0-text-spaced.bin"
```

The spacing-only image passed the Image checker: raw SHA-256
`ed981cbe557913c146b970978bed13e179170078eb930ae120825b52b3b925fb`,
10,135,328 bytes. Guarded physical run 014 confirmed the final layout:
camera frames 016, 032 and 048 show legible spaced text with frame numbers
1, 5 and 8; the SRAM journal records stage 71, each frame number 1–8, and
stage 72. The watchdog returned to FEL after 17.0236 seconds and the
retained journal page was restored. This verifies a changing native NuttX
diagnostic display on the tested PinePhone, with no XNU boot claim.

## AArch64 to AArch32 display handoff build

The diagnostic retains the tested LCD initialization and eight text frames,
then asks a small EL2 HVC monitor to enter an original AArch32 framebuffer
sentinel. Guarded physical runs 015 and 016 established the exception-level
boundary and continued scanout from NuttX's image-owned framebuffer. The
next **build-only** variant moves the base scanout buffer into an explicit
DRAM reservation. It still does not boot XNU; a later kernel must exclude
this physical range from its own allocator.

The [EL2 monitor](../platform/baremetal/pinephone-a64-a32-display-handoff/monitor.S)
and [EL1 producer](../platform/baremetal/pinephone-a64-a32-display-handoff/producer.c)
are original MIT source. The [A32 sentinel and descriptor ABI](../platform/baremetal/pinephone-a32-display-handoff/handoff.h)
are also original MIT source. [Patch 0016](../integrations/nuttx/patches/0016-Enter-original-A32-display-probe-through-EL2-HVC.patch)
changes only the isolated Apache NuttX integration: install the vector while
at EL2, call the producer after successful framebuffer text, expose the base
buffer, compile the copied sources, and shorten the diagnostic heap.
[Patch 0017](../integrations/nuttx/patches/0017-Reserve-PinePhone-scanout-outside-NuttX-image-and-heap.patch)
changes the base buffer address used by the same display-engine initializer.
It zeros and cleans that fixed DRAM range before DE may scan it. The two
overlay buffers and all clock, panel, and DE register setup stay on the
physically tested path.

| Region | Physical range | Ownership |
| --- | --- | --- |
| NuttX image and heap | `0x40000000`–`0x42ffffff` | `CONFIG_RAM_SIZE=50331648` (48 MiB) |
| A32 sentinel | `0x43000000`–`0x4300ffff` | Copy of separately built original payload |
| A32 stack | `0x430f0000`–`0x430fffff` | Dedicated SVC stack set by A32 entry |
| Descriptor | `0x43200000`–`0x43200fff` | 64-byte record at page start |
| Base scanout | `0x47c00000`–`0x47ff4fff` | 720×1440×4 visible bytes, `0x3f5000` page-rounded reservation |
| Retained journal | `0x00012000`–`0x00012fff` | SRAM A1, restored by FEL runner |

NuttX's flat allocator ends at `CONFIG_RAM_END=0x43000000`; the A64 chip
mapping still identity-maps 128 MiB of DRAM. The reserved-scanout build
places `g_idle_topstack` at `0x40638000`, its static overlay buffers at
`0x400dfa60` and `0x4023f360`, and the base plane at fixed `0x47c00000`.
The visible `0x3f4800` bytes end at `0x47ff4800`; the page-rounded
`0x3f5000` allocation ends at `0x47ff5000`, before the `0x48000000`
identity-map boundary. The current staged XNU kernel and allocator begin at
`0x50000000`, so this reservation is disjoint from their observed ranges.
The EL2 monitor requires exactly this framebuffer address and visible size.

In a checkout with patches 0001–0015 and the renderer already copied as
above, copy the original sources and generate the payload C array. Use the
immutable [A32 builder](../scripts/build_pinephone_a32_display_handoff.py)
output and verify its SHA-256. The generated C file is private build output;
the binary itself is not included in patch 0016.

```sh
board_src="$lcd_work_dir/nuttx/boards/arm64/a64/pinephone/src"
common_src="$lcd_work_dir/nuttx/arch/arm64/src/common"
cp -n "$repo_root/platform/baremetal/pinephone-a64-a32-display-handoff/monitor.S" \
  "$common_src/ahv_el2_hvc_monitor.S"
cp -n "$repo_root/platform/baremetal/pinephone-a64-a32-display-handoff/producer.c" \
  "$board_src/ahv_a32_producer.c"
cp -n "$repo_root/platform/baremetal/pinephone-a32-display-handoff/handoff.h" \
  "$board_src/handoff.h"
cp -n "$repo_root/platform/baremetal/pinephone-a32-display-handoff/handoff.c" \
  "$board_src/ahv_handoff_validate.c"
python "$repo_root/scripts/generate_pinephone_a32_payload_c.py" \
  "$repo_root/work/a32-display-handoff-payload-002/a32-display-handoff.bin" \
  "$board_src/ahv_a32_payload.c" \
  --sha256 4ae3d64626961a9196ded6712cb35ec9f362041172a7672309c0df8710ac359b
cd "$lcd_work_dir/nuttx"
git apply --check "$repo_root/integrations/nuttx/patches/0016-Enter-original-A32-display-probe-through-EL2-HVC.patch"
git apply "$repo_root/integrations/nuttx/patches/0016-Enter-original-A32-display-probe-through-EL2-HVC.patch"
git apply --check "$repo_root/integrations/nuttx/patches/0017-Reserve-PinePhone-scanout-outside-NuttX-image-and-heap.patch"
git apply "$repo_root/integrations/nuttx/patches/0017-Reserve-PinePhone-scanout-outside-NuttX-image-and-heap.patch"
python - <<'PY'
from pathlib import Path
config = Path('.config')
old = 'CONFIG_RAM_SIZE=134217728\n'
text = config.read_text()
assert text.count(old) == 1
config.write_text(text.replace(old, 'CONFIG_RAM_SIZE=50331648\n'))
PY
make -j8 > "$lcd_work_dir/a32-reserved-scanout-build.log" 2>&1
cp -n nuttx.bin "$lcd_work_dir/Image-fel-a32-reserved-scanout.bin"
cp -n nuttx "$lcd_work_dir/Image-fel-a32-reserved-scanout.elf"
```

The reviewed producer masks EL1 interrupts after validating the descriptor
and before copying into reserved memory. The first masked build, SHA-256
`daf09dee5410be9b2f0f8f86489f2ed55e80c9f8cc84889ad11b622b1b338459`,
passed guarded physical run 015: retained journal stages 73, 80, 81, 82 and
83, A32 CPSR `0x1d3`, visible framebuffer change, watchdog FEL recovery in
16.929 seconds, and SRAM restoration. Its A32 text was tightly spaced.
The spaced-payload Image, SHA-256
`0129fa47bd9c0492b6e81d43bd2f951b511e867a3f94f95e8efcee4074b318e6`,
passed guarded physical run 016 with the same A32 stages and legible text.
The current reserved-scanout Image is 5,994,272 bytes, SHA-256
`bedc1e5a530a3c77da705a595e8edd60e67bf016c846241313470f205b050e29`.
The Image checker passed with entry/load `0x40080000`, text offset
`0x480000`, size field `0x5b8000`, and flags `0xa`. The installed vector
is 2 KiB aligned at `0x4008f800`; its lower-A64 synchronous HVC slot is
`0x40090000`. The EL2 handler validates HVC immediate `0x4846`, EL1h
source, fixed descriptor address and fields, then enters ARM-state SVC at
`0x43000000` with interrupts masked and EL1 MMU and caches disabled.
The bounded QEMU control (retained privately at
`work/a32-reserved-scanout-qemu-001/report.json`)
passed valid A32 entry and rejected wrong HVC, descriptor, and framebuffer
address requests. It does not validate physical DE scanout or cache handoff.
The reserved-scanout monitor now requires the fixed base at `0x47c00000`;
the linked Image subsequently passed physical run017, recorded below.

## Observed build and handoff contract

The local build at `work/nuttx-pinephone-lcd-001` passed compilation and the
artifact checker. Its raw `nuttx.bin` was 10,123,040 bytes with SHA-256
`002ef4b281913d5ee03e287b3607d41d12c8e26e8246e98be73f8e80a42131f7`;
deterministic `Image.gz` was 159,138 bytes with SHA-256
`4cd43cd17db293485b773b4b6ca49d7b56a61561c79b058a558cef9c10bbf2de`.
These are observations, not expected hashes for every host rebuild.

The raw ARM64 Image header has `ARMd` magic, `text_offset=0x480000`,
`image_size=0x9a8000`, and `flags=0xa` (including the physical-base flag).
The ELF entry and sole load segment begin at `0x40080000`. The header extent
is 2,272 bytes beyond the raw file size and remains far below the observed
JumpDrive U-Boot FDT load at `0x4fa00000`. The artifact checker verifies the
header, ELF segment, gzip round trip and this memory bound. The old project
probe stager accepts a different Image offset and must not be reused for this
artifact without a separate reviewed diagnostic contract.

The phone's display was observed working under the existing JumpDrive Linux
framebuffer and, after the guarded direct-FEL iteration above, under this
NuttX diagnostic. The standalone SPL and NuttX image do not establish touch
or native XNU behavior.

The spaced Image above subsequently passed physical run016: the camera shows
readable A32 handoff text and both frame labels; the retained journal reaches
stage83, followed by automatic FEL recovery. See [the physical handoff report](69-pinephone-aarch32-display-handoff.md).


The reserved-scanout build was executed in physical run017. DE channel1 and
the CPU framebuffer pointer both report `0x47c00000`; the A32 sentinel reaches
stage83 and is visible in Vimzo frame059. All147 records commit, watchdog
recovery takes16.909 seconds, and SRAM restoration passes. No storage sectors
are written. See [the current scanout result](70-pinephone-native-scanout.md).
