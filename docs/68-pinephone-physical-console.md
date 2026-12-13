# 68. Physical PinePhone framebuffer text

## Scope

AHV-021 builds on the camera-verified RGB pattern in physical run012. The
immediate acceptance is readable, changing diagnostic text on the real LCD,
with source-tracked rendering, explicit CPU-to-display cache publication and
automatic FEL recovery. This is a standalone NuttX diagnostic. It does not
claim an XNU boot, SpringBoard, touch or physical UART reception.

The renderer is original portable C, independent of NuttX and Apple APIs.
Platform integration retains ownership of the framebuffer, synchronization,
cache maintenance and hardware setup. A later XNU handoff must preserve that
contract across the AArch64-to-AArch32 transition; a successful NuttX display
test alone does not establish that transition.

## Validation gate

- Host tests: buffer bounds, padded stride, glyph placement and line handling.
- Build: preserve the prior pattern artifact and hash the new raw Image.
- Hardware: verify the upload, launch under the existing 16-second watchdog,
  capture different readable frame numbers via Vimzo, retrieve the SRAM log
  after FEL recovery, and restore the saved journal page.
- Storage: no SD/eMMC sector writes in this test.

## First physical text run

Run013 uploaded and verified image SHA-256
`f925dd8881dc32d94315ac4f09abaf4e6afb13167fbc34a5b78403417eb5d9e1`.
The camera shows the diagnostic title and frame counters 1, 5 and 8 in private
frames016,032,048. The SRAM journal records stage71, frame values1–8, then
stage72; recovery and restoration succeed. Adjacent text rows look cramped in
the camera view, so a separate spacing revision is being prepared.

The text describes the successful NuttX display initialization. It is not an
XNU boot log. Each update clears ARGB overlays and cleans all three pixel
ranges with `up_clean_dcache`, which performs the platform cache publication.
The camera demonstrates these updates on this run; it is not a full cache or
long-session stability test.

## Native handoff boundary

The existing generic `platform/native/pinephone-xnu-display/display.c` copy
core accepts caller-supplied geometry. Its `service.c` integration still
requires 320×480 and uses a 1280-byte row buffer. Those constraints must be
removed or isolated before physical 720×1440 support. A physical surface at
stride2880 needs 4,147,200 visible bytes (`0x3f4800`) and a page-rounded
reservation of `0x3f5000`. The service's separate default CoreSurface backing
needs another nonoverlapping allocation if retained.

The next handoff should carry a version, physical base, allocation length,
width, height, stride, format and cache policy. Reserve those bytes outside
both the loader and XNU allocator. Do not hardcode a framebuffer symbol from
one NuttX build: its physical address can move when the binary changes.

A storage-free AArch64-to-AArch32 sentinel should keep DE scanning the same
buffer, validate the descriptor, draw through the generic copy/text routines,
and report via the retained journal. Confirm the changed pixels on camera.
That requires a reviewed exception-level handoff: current NuttX display setup
runs after entering AArch64 EL1, whereas the existing AArch32 probe starts by
transitioning from EL2. Simply branching between them is insufficient.

The renderer also cross-compiles for freestanding AArch32 Cortex-A53 with no
undefined symbols (`work/framebuffer-console-a32-001`). That is build
compatibility only; this turn does not execute its AArch32 form on the phone.


## Spaced text and repeated updates verified

Patch0015 adds a left margin and blank rows without changing hardware setup.
Physical run014 uses image SHA-256
`ed981cbe557913c146b970978bed13e179170078eb930ae120825b52b3b925fb`.
Camera frames016,032,048 visibly show readable diagnostic text and counters
1,5,8. The journal contains all eight updates between stages71 and72, without
missing or torn records. Watchdog recovery takes 17.024 seconds; the saved
SRAM page is restored and verified. The phone is back in FEL and the camera
capture has stopped. No storage sectors were written.

AHV-021's diagnostic-text acceptance is met. Full host checks pass 11 CTests
and 250 Python tests; the focused renderer ASan/UBSan run passes. All15 NuttX
patches apply in order to pinned upstream file contents, and the Image check
passes. See [the evidence manifest](../validation/pinephone-physical-console.json).
The final text build preserves the original RGB-only image for comparison.

Next acceptance: a reviewed A64-to-A32 display handoff with visible changes
from the 32-bit sentinel, preserved buffer guards, retained logs and watchdog
recovery. No physical XNU, touch, UART reception, VSync/tearing guarantee or
long-running application session is established by these diagnostic runs.
