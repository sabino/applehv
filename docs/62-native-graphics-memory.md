# 62. Native graphics-memory reservation

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [touch](85-pinephone-touch-gate0.md) and [brightness](88-pinephone-settings-brightness.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

AHV-020: the partial PinePhone machine already backs RAM for XNU and its
userspace. The remaining legacy graphics pool was advertised at an iPod
physical address that the native machine does not back.

## Observed fault

A read-only capture stops SpringBoard in Mach exception handling. A
CoreGraphics worker is executing a 32-byte pixel store through user address
`0x02f4b000`; the saved fault status is `0x808`. QEMU records an invalid
physical write at `0x0f400000`. A second capture walks the actual task page
tables and confirms that exact virtual-to-physical mapping. The thread then
waits for an exception reply; this is not ordinary slow rendering.

The staged Apple tree advertises a 12 MiB `vram` region at that old physical
address. Original IOCoreSurfaceRoot obtains the named region and registers
it as `PurpleGfxMem`. The native scanout is a separate allocation, which
explains why verbose console text could display while application drawing
faulted.

## Diagnostic memory layout

The private work-copy change relocates that same graphics pool into existing
QEMU RAM. It preserves its size and every other tree property; only two bytes
of the serialized tree change. The kernel, userspace, display adapter and
bootargs remain unchanged in the isolation run.

| Region | Half-open physical range | Ownership |
| --- | --- | --- |
| Modeled RAM | `0x40000000–0x60000000` | QEMU's 512 MiB RAM |
| XNU advertised memory | `0x50000000–0x57400000` | Includes staged kernel; first-free boundary is `0x506c0000` |
| Native scanout | `0x57e00000–0x57e96000` | Existing 320×480 framebuffer |
| Separate default surface (later correction) | `0x57f00000–0x57f96000` | CPU-rendered CoreSurface backing |
| Relocated graphics pool | `0x58000000–0x58c00000` | Reserved for original CoreSurface allocations |

The graphics pool is backed RAM and excluded from XNU's reported general
memory size. It overlaps neither scanout nor staged modules. This uses a
native memory allocation instead of adding emulated RAM at an obsolete
Apple address. No QEMU source change is required for this correction.

These addresses are a diagnostic layout, not a validated physical boot
contract. The real-phone image must derive its usable memory and exclusions
from the actual bootloader handoff, including firmware, panel and DMA
reservations. DRAM training and physical display execution remain separate
board bring-up work.

## Executed checks

`applehv/memory_layout.py` validates named, page-aligned 32-bit reservations
against backed RAM, rejects overlaps and overflow, and requires complete
backing even across multiple ranges. Synthetic tests exercise valid
boundaries, holes, ambiguous names and rejected layouts. A check of this
actual diagnostic layout passes; the old graphics address is rejected.

The isolated boot completes a 103.93-second headless snapshot run with
unchanged inputs and backing card, then exits QEMU through QMP with status 0.
The new `vram` registration uses the corrected address. The trace no longer
contains the old invalid physical write or fault status `0x808`; the graphics
worker advances to later buffer pages. SpringBoard restarts during the run,
and the final capture still shows console text. This fixes the measured
unbacked pool, but does not establish a completed graphical boot. The following captures identify a different fault: the native scanout is
mapped without user-write permission. See the
[evidence record](../validation/pinephone-native-graphics-memory.json).

## Native scanout permissions

The next read-only capture walks the new fault mapping: user address
`0x03080000` targets the actual scanout at `0x57e00000`, with a read-only
small-page descriptor. The drawing operation faults at its first store;
its 296-pixel width, 320-pixel stride and 20-row count are valid for this
surface, rather than evidence of a fill-loop count overrun.

Exact-driver inspection identifies the distinction missed in the initial
binding: normal CLCD region-backed surfaces use descriptor direction 3;
the legacy physical fallback uses direction 2. The native adapter inherited
the fallback setting. A fresh private binding uses direction 3 for the
CPU-written native scanout. The rebuilt module differs by exactly that one
configuration byte; all entry addresses and other staged inputs are stable.

The 105.47-second run retains SpringBoard PID15 with eight threads, and the
formerly faulting worker is no longer captured in exception handling. A
subsequent read-only capture stops at display-copy boundaries. Sequence 5
shows the actual iTunes connection/setup artwork and battery indicator on the
native scanout. Other submitted buffers are black, and later console output
overwrites the shared surface. This is the first validated native graphical
setup screen, not the home screen or an input test. No physical phone runs.

The exact PTE after the direction change has not been recaptured; completed
original rendering into the same framebuffer and visually inspected setup
artwork establish successful pixel writes. Console ownership is now the
immediate display integration issue.

## Graphical boot and separate serial output

A 110.46-second snapshot run selects the original graphical boot mode, removes
`-v`, disables the IOKit override that forces video-console painting and uses
`serial=1`. The original serial boot route clears the console-output gate
before graphics initialization. UART output continues after the one-shot
console claim. The earlier `serial=0` claim experiment is preserved: operation
7 disabled output before switching dispatch, which silenced the UART.

The bootstrap preloads the original firmware's decoded Apple-logo image into
the native scanout. An early guest screenshot shows that logo without console
text. This does not execute Apple's original BootROM/LLB/iBoot chain. Inputs
and backing card remain unchanged and QEMU exits zero. SpringBoard PID15 is
present with seven threads, but the final image is black; graphical mode alone
does not establish a persistent setup screen or a usable home screen.

## Separate default-surface storage

The previous adapter used scanout RAM as the default CoreSurface backing.
Copying another surface into scanout therefore overwrote the default source,
and returning to the default surface skipped copying. The source now requires
a distinct, page-aligned default allocation with validated nonoverlapping
32-bit ranges, and copies every selected non-null surface. A host regression
executes setup and A → B → A presentation, checking whole-frame equality and
unchanged default-source contents alongside one-shot console ownership.

The private layout reserves the default surface at `0x57f00000–0x57f96000`.
Its original-source build passes and a 110.06-second snapshot run retains
SpringBoard PID15, external UART output and unchanged inputs/card, then exits
QEMU zero. The final image remains black; this correction establishes source
preservation, not a persistent UI. Full source suite: 9 CTests, 207 Python
tests in `work/native-graphics-handoff-tests-002.log`.

## Copy-path diagnosis

A subsequent 68.44-second debugger capture records all eight initial display
submissions. The default backing retains the original boot logo at sequences
1–4 and the real iTunes setup artwork at sequences 5–8. Nevertheless, the
scanout contains only zeros after every copy, while all four provider power
fields are enabled. This proves a presentation failure in that experiment;
the final black screenshot alone had not distinguished it from screen sleep.

The original descriptor `readBytes` route calls a legacy physical-to-virtual
copy routine and can return the requested byte count without verifying the
copied pixels. That routine assumes the original linear physical mapping;
our reserved graphics buffers lie outside XNU's advertised allocator range.
The private follow-up uses an explicit original IOMemoryMap, bounded reads
from its kernel virtual address, and releases the mapping after a frame.
The first follow-up run was externally interrupted and is recorded as such,
not a clean completed run. The original Apple logo is retained.

The corrected mapping path then completes a separate 57.8-second debugger
run, with unchanged inputs and clean GDB/QEMU exits. Actual scanout contains
the original logo at sequences 1–2 and the real iTunes setup screen at
sequences 3–8. At sequences 5–8, default source and scanout are byte-identical.
These are screenshots of the displayed framebuffer, not merely an image
recovered from an undisplayed source allocation. The copied surface therefore
survives the observed swaps. A new visible prototype uses this tested path.

## Later explicit blank submission

A continuous visible-run timeline now shows setup artwork at 56.2 seconds,
followed by an opaque-black scanout at 64.7 seconds. At that transition the
selected surface becomes null while the separate default backing retains
the intact setup image. The provider power fields remain enabled. Thus this
later blank is an explicit guest submission, distinct from the failed copy.
It is consistent with an idle/power transition, but the originating decision
has not yet been traced. Native touch and wake-button input are still absent.

## Next acceptance

Identify the later black-screen transition and validate power/wake behavior.
The mapped-copy capture ends at sequence 8; it does not certify later
stability or prove that a subsequent blank is normal screen sleep. Implement
and validate native input before calling this an interactive setup or home
screen. Keep the original logo and external serial diagnostics.

## PinePhone panel handoff

The [2026-09-28 panel trial](../validation/pinephone-xnu-panel-handoff-2026-09-28.json)
maps NuttX's live `0x47c00000` 720×1440 scanout as Device memory and issues a
DSB after each present. NuttX cleans its framebuffer cache before the AArch32
handoff. The AppleH1CLCD-compatible service expands a 320×480 XRGB surface
2× into the center of that scanout. The trial retains the ANX7688 defined-OFF
charging pins and leaves PH10 backlight control on. The guarded U-Boot script
keeps its exact 2470-byte selector-compatible size; only the display-module
size check changes, with a regenerated CRC.

The exact lit-panel module reached `BOOT_TIME` and the original
`IOMobileFramebufferUserClient` in QEMU. A 720×1440 screenshot shows the
original iTunes connection graphic. On the phone, the first two submitted
frames carried the known four-color pattern (`rgb=233568`); the third came
from the original client's surface (`rgb=36661`, `raw=190261`). The physical
scanout probe reported nonzero pixels and the same frame-3 mix as QEMU. UART
is the physical evidence for this run; no panel photo was captured. This
establishes the XNU-owned write and presentation path through the active
scanout buffer, not a persistent home screen or input path.

The 180-second BSD reboot callback fired, WDOG0 returned the phone to
Jumpdrive, and the selector reset to `D`. Before and after, full read-only
copies of the 512 MiB data volume passed fsck with the clean bit set. The
root SHA-256 stayed unchanged, battery remained at 34%, and UART had no
queue-full, failed-start, or panic lines. AHVBOOT retains byte-for-byte
rollback copies for the kernel, Apple tree, display module, timer, and guarded
script. The later guest-initiated blank transition and SpringBoard rendering
remain separate work.

A repeat physical boot provided direct visual confirmation: the user saw the
colored quadrants and then the iTunes graphic. The backlight stayed on, but
the image flashed to black and reappeared before the screen went black. UART
still showed nonzero submitted and scanout frames. This verifies the panel
handoff, while leaving sustained visibility unresolved. The service had been
clearing the entire live scanout before copying every frame; on a scanning
panel that can expose black between successive frames. It now clears the
panel only before the first surface copy or after an explicit background fill.
A host test checks that the previous image remains intact when a new copy
begins. The adjusted module reached the original framebuffer client in QEMU,
produced the same captured iTunes graphic, and completed one physical boot
with clean timed reboot, fsck exit 0, and unchanged root. The user missed the
adjusted boot, so a visible flicker improvement has not been confirmed.
[Run evidence](../validation/pinephone-xnu-panel-visibility-2026-09-28.json).

The earlier QEMU caller trace identified a separate later black frame: it is
a null-surface swap requested by SpringBoard's `SBAwayController dimTimerFired`
through LayerKit. Removing the copy-time clear does not override that guest
screen-blank request. A persistent interactive image needs a wake/input path
or an explicitly diagnostic hold-frame mode; the current phone trial proves
neither.

## Measured A53 scanout copy, 29 September 2026

Once the original SpringBoard client was drawing the post-setup lock screen,
guest CNTPCT samples measured 44 full-frame copies at a mean of 163.2 ms
through the byte-wise 2× scaler. The software frame timer returned to an
approximately 16.7 ms interval after the screen blanked, so the dominant
active-screen cost was the copy into Device-mapped scanout. The original
QEMU client also reached blank in the same timing-probe build; its 76 copied
frames averaged 11.9 ms, demonstrating that TCG timing cannot stand in for
the physical A53 here.

The scaler now uses one aligned 32-bit source-pixel load and four aligned
32-bit destination stores, retaining the original byte path for unaligned
buffers or strides. The private physical binding still maps scanout as
Device memory and issues its DSB before presentation. The original QEMU
client reached blank without panic; 85 frames averaged 6.7 ms. On the phone,
39 frames averaged 144.1 ms. Both phone runs cleanly rebooted through the
watchdog, had no queue-full or failed storage requests, returned a clean
data-volume bit and read-only `fsck_hfs -dfn` exit 0, and left the root hash
unchanged. These numbers are recorded in
[the paired validation record](../validation/pinephone-display-copy-2026-09-29.json).
The phone trial had no panel observer, so a subjective smoothness change is
unverified. The remaining ~144 ms copy cost calls for a memory-type review
before changing CPU voltage or clocks.
