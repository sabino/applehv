# 58. Native framebuffer copy and the IOKit boundary

AHV-020 adds an original freestanding RAM framebuffer-copy backend. It is a
component for the native driver, not an integrated XNU display service or a
physical PinePhone panel implementation.

## Implemented and executed

`platform/native/pinephone-xnu-display/display.c` validates complete layouts
before copying visible XRGB8888 bytes between mapped buffers. It supports
different source/destination strides, preserves destination padding and
rejects invalid/undersized/overflowing/overlapping layouts. Exact self-copy
is a validated no-op. Copy controls are saved before any write so copying
pixels cannot corrupt a descriptor used by a subsequent row. The caller
retains responsibility for locking, mapping lifetime, cache visibility and
presentation completion. No allocation, libc or floating-point operation
is required. No scaling, color conversion, blending or 3D rendering occurs.

Focused host tests exercise different strides and sentinels, malformed
layouts, address overflow, overlap, self-copy and descriptor storage within
the destination. The last case caught a real issue in review: rereading
metadata after writing could change subsequent loop bounds. The final core
uses validated local controls throughout the copy.

The original bare-metal diagnostic enters AArch32 SVC through the existing
ARM64 wrapper and executes this same Thumb backend. It copies a 320x480
four-color source with 1296-byte rows to the partial QEMU machine's
1280-byte-stride framebuffer. Guest code checks every pixel, source padding,
destination guards and no pixel changes after rejecting invalid stride.
The runner independently compares every RGB byte of QEMU's screenshot to
the expected image, rather than accepting a serial pass marker alone.

Final run `work/native-display-copy-003` passes all 153,600 pixels and exits
through QMP with status zero. Image SHA-256 is
`88fef5f0d82ce586e97c00a3ea19f0112a03697f442ea7b366d886e99d9cd42d`.
The complete A32 ELF has no undefined symbols. Source hashes are checked
before and after build/run. Earlier runs remain as exploratory/revision
controls; the compact evidence identifies the final accepted source set.

Reproduce without Apple firmware or a storage image:

```sh
python3 scripts/run_pinephone_display_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --out work/native-display-copy-next
```

Output must not exist. The runner builds a synthetic FDT, runs headlessly
with RAM only, captures the framebuffer and closes QEMU. It requires the
existing Clang/LLVM and dtc tools. The probe is deliberately tied to the
partial QEMU machine's RAM scanout and is not a physical flash image.

## IOKit integration boundary

Exact local kernel analysis confirms the shared IOMobileFramebuffer start
path calls both hardware start and initial surface setup. AppleH1CLCD's
implementations depend on Samsung registers; replacing only the panel-enable
wait would leave the following setup reading the wrong hardware. Native
callbacks must derive geometry and a real CoreSurface memory descriptor
from the native framebuffer allocation. Later swap, power and raw-register
callbacks also require native implementations or explicit rejection before
requests are queued.

GraphicsServices asks for the `AppleH1CLCD` class, with `AppleMX31IPU`
fallback. It caches its initial LCD lookup attempt, so a generic differently
named service or publication after that lookup is not a demonstrated match.
The new service needs a verified class-matching route and early publication.

The next integration acceptance is original-client discovery/open and a
correct framebuffer geometry/memory query, with no Samsung MMIO or platform
function wait. Then submit a real surface through the original interface,
copy it with this backend and deliver exactly one completion after the
actual operation. VSync/presentation timing is a separate contract; a copy
return must not be advertised as physical scanout completion.

Read-only inspection of the original 4A102 framework and kernel establishes
selectors 3 (default CoreSurface ID), 8 (display size), 4/5 (swap begin/end)
and 9 (enable/disable VSync notifications). Swap-end carries a 0x80-byte
structure whose complete field policy remains unresolved. The original
completion path releases the queued swap and wakes waiters; VSync uses Mach
messages to registered notification ports. Returning successful method calls
alone does not implement this contract. Surface allocation lifetime and the
full submission structure are the next bounded analysis tasks.

## Other emulator references

[S5LBox's CLCD model](https://github.com/j0shua-SYSON/S5LBox/blob/6f203ba550b49afadee008c7eb55373a838eed33/core/src/soc/clcd.c)
is the more direct AppleH1CLCD reference. It models Samsung window registers
and VBlank interrupts and separately extracts framebuffer pixels from guest
RAM for host presentation. That separation helps explain the original
driver's swap/completion expectations. It does not implement the A64 display
controller or a native XNU provider. Its pixel extraction is explicitly a
host observation path, with autonomous scanout and other features unresolved.
The inspected local checkout matches the pinned revision; no upstream code
was built or copied into this backend.

[PurpleHLE's framebuffer port](https://github.com/bachimusprime/PurpleHLE/blob/1ee3e9ebd977a5eae736229d4d3016833a41791b/src/starlet/armv6/Kernel/IOKit/FrameBufferPort.cpp)
offers a userspace-emulation protocol sketch. Several methods are marked
as guesses; swap-start returns a sentinel, and swap-end/wait do not transfer
pixels. Its synthetic surfaces and guessed VSync period can suggest questions
for original-binary inspection, but do not establish a working native driver
or verified ABI. No project license was identified at that revision, so the
inspection remains reference-only. Neither project closes our native display
integration gate by itself.

## Physical panel reference

The pinned NuttX [pinephone_lcd.c](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/boards/arm64/a64/pinephone/src/pinephone_lcd.c)
contains backlight/PWM, panel reset and ST7703 command sequencing. Its DCS
writer selects short or long packets by command length, and panel startup
includes a 120 ms delay entry. It depends on separate A64 DSI, D-PHY,
TCON, display-engine and power setup. This file is therefore one part of
the eventual physical backend, not a drop-in replacement for AppleH1CLCD.
The source revision/hash and broader integration map are in
[chapter 56](56-pinephone-display-source-map.md).

## Verification and remaining scope

`make test` passes 8 CTests and 193 Python tests. After tightening serial
marker ordering, both focused evidence-verifier tests pass again and the
final A32 QEMU run passes. No Apple code, physical phone, storage image or
PMIC operation runs in this probe. The native iPhone OS graphical session,
physical panel, touch and GPU remain unvalidated. See the
[contract](../specs/guest/native-display-copy.json) and
[compact evidence](../validation/pinephone-native-display-copy.json).
