# Original Apple-logo handoff screen

Status, 29 September 2026: a paired graphics-mode handoff and an original
AppleH1CLCD-compatible default surface now carry the extracted logo through
the first two XNU presents. QEMU's first 720x1440 frame shows the centered
logo on black; the phone's first two scanout probe values match QEMU exactly.
The phone reached the original framebuffer client and rebooted cleanly into
Jumpdrive. Nobody watched the physical panel during this unattended run, so
visible continuity on the panel still needs direct confirmation. The earlier
white-cursor result below remains the historical starting point.

The `AARCH32 KERNEL HANDOFF / ENTERING XNU` panel text comes from our
[A32 handoff](../platform/baremetal/pinephone-a32-kernel-handoff/main.c), separately
from the U-Boot serial echo. The optional candidate replaces its screen drawing
with a black background and the previously extracted original Apple-logo pixels.
The [documented decoded asset](62-native-graphics-memory.md) stays private.
No Apple artwork or firmware is stored in the source tree.

## Preparation

The builder deliberately accepts only the reviewed initializer, original payload,
decoded framebuffer and no-watchdog script hashes. A changed baseline requires
review, rather than an automatic rebase. Output directories must not exist.

```sh
python scripts/prepare_pinephone_handoff_logo.py \
  --out work/handoff-logo-next \
  --initializer work/native-physical-graphical-001/bundle-fixed/native/initializer.bin \
  --boot-script work/native-xnu-continuing-cp15ben-physical-029/native-no-watchdog.scr \
  --logo-framebuffer work/native-boot-logo-001/applelogo-xrgb8888.bin \
  --handoff-payload work/a32-kernel-handoff-001/a32-kernel-handoff.bin

python scripts/check_pinephone_handoff_logo.py \
  --candidate work/handoff-logo-next --out work/handoff-logo-check-next
```

The check requires Clang/LLD/LLVM tools, a host C compiler, QEMU system AArch64
(with cortex-a15 support), and Pillow for a preview. It executes no Apple kernel.

## Layout and behavior

The logo's 96x160 original grayscale rectangle is copied losslessly from the
documented framebuffer. A 2x integer scale preserves its shades and transparent
padding. The resulting 192x320 rectangle is centered at (264,560) on the
720x1440 panel; the visible glyph sits slightly above center as in the asset.

U-Boot loads the 15,360-byte asset at `0x43008000`, inside the already reserved
64 KiB A32 payload region. It ends at `0x4300bc00`. The initializer's unchanged
producer copies only the original 3520-byte code payload to `0x43000000`, leaving
the logo region untouched. Its existing cache-clean sequence is retained.
The source-reviewed initializer heap ends before this reservation.

The recovery microSD selector checks that `/native/native.guarded.scr` is exactly
2,470 bytes. The candidate keeps that size by using the script's existing
padding for a bounded 15,360-byte load from eMMC `mmc 1:3`. A missing or short
logo does not prevent XNU entry; the handoff checks the asset hash before drawing.
The preparation script asserts the selector-compatible size and both script CRCs.

Only initializer bytes `[321562,325082)` change. The new payload is 1768 bytes,
padded to the original size, preserving the initializer's length, header, layout
and remaining bytes. Original CPU/descriptor/bootargs checks, journal stage100,
kernel entry and r0 bootargs pointer are retained. A bad asset checksum skips
drawing and still enters the kernel. Invalid handoff metadata still rejects entry.

UART diagnostics remain enabled. This replaces the handoff panel text; it does
not suppress every earlier loader screen or prevent later kernel drawing.
No XNU display service, panel-register, PMIC, timer, kernel or NVRAM change is
included. The current UART-only physical baseline is the intended integration.

## Results and physical integration

Private evidence: `work/native-handoff-apple-logo-20260926-001/`.
The committed tooling reproduces the exact same initializer, logo and script
hashes as the initial isolated implementation. Three generic-QEMU runs pass:

- Real extracted logo: every framebuffer byte matches the expected image;
  a synthetic kernel-entry stub receives the original bootargs pointer.
- Corrupt logo: no screen mutation, kernel entry still reached.
- Invalid descriptor: no screen mutation and no kernel entry.

Host synthetic tests check every pixel, surrounding guards, invalid geometry,
allocation bounds and checksum rejection. These establish code behavior, not
physical DSI output or retention through the actual U-Boot/NuttX loader path.

The physical run is recorded in
`work/handoff-logo-selector-compatible-20260926-002/physical-result.json`.
The recovery selector loaded the 2,470-byte script, U-Boot loaded the logo
asset, and XNU produced its existing UART thread snapshot. The user observed
the logo briefly, followed by one white block cursor on black. The exact later
framebuffer writer has not been identified. The initializer and script backups
are in that private work directory for rollback. Kernel, timer, device tree,
console and other boot blobs were unchanged for this visual run.

The exact preparation/integration handoff is recorded in the private README;
this source change does not itself authorize or perform a concurrent device write.

## Logo-only boot candidate

The requested screen sequence is black until the display initializes, then the
extracted logo until the real UI takes ownership. Boot text, the RGB/overlay
pattern and the top-left cursor are excluded. UART remains available.

`scripts/prepare_pinephone_logo_only.py` prepares this separate candidate:

```sh
python scripts/prepare_pinephone_logo_only.py \
  --out work/logo-only-next \
  --initializer work/native-physical-graphical-001/bundle-fixed/native/initializer.bin \
  --initializer-elf work/nuttx-pinephone-lcd-trace-001/Image-fel-a32-kernel-fast.elf \
  --boot-script work/native-xnu-continuing-cp15ben-physical-029/native-no-watchdog.scr \
  --logo-framebuffer work/native-boot-logo-001/applelogo-xrgb8888.bin \
  --handoff-payload work/a32-kernel-handoff-001/a32-kernel-handoff.bin \
  --bootargs work/native-physical-graphical-001/bundle-fixed/native/bootargs.bin
```

The pinned original-source NuttX ELF reproduces every initializer byte except
the previously reviewed Image-header offset correction. The new 220-byte A64
renderer fits inside the obsolete 552-byte test-pattern function. The old entry
returns immediately; a separate entry draws before backlight initialization.
The existing cache-clean routine publishes the base and transparent overlays.
The first videoinfo query no longer clears the base image. The diagnostic text
function returns success without drawing or its former 700/900 ms delays.
The Image length, hardware initialization, handoff producer and memory layout
remain fixed. Every changed interval is recorded and bounded by the builder.

Boot arguments already had `serial=1`, no `-v`, and `io=0xffdf8fff`, but their
`Video.v_display` field at offset `0x18` was zero. The private kernel's
`_PE_create_console` selects text operation 2 for zero and graphics operation 1
otherwise. The candidate changes only that byte in bootargs and builds the A32
handoff to require mode 1. These two artifacts must be installed together.
Kernel, timer, console module and tree are untouched. The native script also
sets stdout/stderr to serial and remains exactly 2,470 bytes.

### Executed evidence

Private artifacts: `work/native-logo-only-20260926-001/`.

- The existing handoff checker passes with graphics-mode metadata: exact logo
  pixels and kernel-entry ABI, corrupt asset continuation and invalid descriptor
  rejection. Host synthetic renderer checks also pass.
- `execution-002/` executes the actual patched A64 initializer functions on
  generic QEMU: correct pixels, old pattern entry leaves them intact, text
  returns success, sampled callee-saved registers survive. Corrupt artwork
  produces black and still returns normally. The first harness attempt is
  retained in `execution/`; it failed before execution because QEMU's generated
  DTB overlapped a raw initializer load. Loading the initializer as an Image
  resolves that harness conflict.
- A 12-second private XNU run using the physical kernel/tree/console and timer
  015 preserves every logo pixel in mode 1 while UART continues. An otherwise
  matching mode-0 control clears the logo and leaves exactly an 8x16 white
  cursor at (0,0). Both end at PC `0xc0160ca0` in this no-card model. This
  reproduces the screen difference; it does not establish physical boot progress
  or reproduce the phone's later 55-thread snapshot.

At that earlier checkpoint, the full display sequence still needed a paired
graphics-mode boot. The later integration below retained the current timer,
kernel services and rollback files while making that change.

## Paired logo-only integration, 29 September 2026

The first full-card QEMU attempt changed `Video.v_display` to 1 without loading
the matching A32 handoff. It sat at the secure-entry return point without UART.
The mode-0 control reached UART. The corrected run loaded the prepared
graphics-mode `handoff.bin` with its boot arguments, and reached the original
`IOMobileFramebufferUserClient::attach(AppleH1CLCD)` at 25.9 seconds. Its
first screenshot is a centered logo on black; SpringBoard's normal blank
occurred at 53.9 seconds, with no panic. This pair must stay together.

The current phone initializer is the previously prepared logo-only candidate,
which removes diagnostic text, overlay color bands, and cosmetic delays. The
guarded boot script now routes stdout and stderr to UART, preserves every
boot-file size check, loads the private 320x480 logo into the reserved default
surface at `0x57f00000`, and remains exactly 2,470 bytes for the recovery
selector. The native display binding no longer paints a quadrant test pattern
over that backing. The private image is transferred as a 5,358-byte gzip
stream, expanded on Jumpdrive, and checked against its full image hash; it is
not committed.

The physical trial began from a clean, hash-pinned data volume and exact
AHVBOOT rollback copies. The first two scanout probes matched QEMU verbatim:
`nonzero=840 mix=b28d9ba1`. Original framebuffer-client attach appeared at
35 seconds, and the normal screen blank at 57 seconds. A UART clean-reboot
token at 150.1 seconds led to BSD reboot at 152.2, WDOG0 at 154.7, and
Jumpdrive at 157.3 seconds. There were no panic, MMC queue-full, or failed
request lines. The full 512 MiB post-run data copy has SHA-256
`c431a33f7e5945693e84095e77ec867fc12546b4b9499df4b816047ecbb26c74`,
its clean bit is set, and read-only `fsck_hfs -dfn` exits 0. The root hash
remains `a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Jumpdrive battery readings were 34% before and after the bounded run while
charging. Private evidence and exact rollback copies are under
`work/native-logo-polish-20260929-001/` and
`AHVBOOT:/native/rollback-logo-polish-20260929/`.
