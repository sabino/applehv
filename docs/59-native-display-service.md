# 59. Native display service and the media startup boundary

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [touch](85-pinephone-touch-gate0.md) and [brightness](88-pinephone-settings-brightness.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

AHV-020 now has a private, bounded integration of the original framebuffer
copy backend with the 4A102 IOMobileFramebuffer service. A mapped-descriptor
capture verifies the original Connect to iTunes/setup graphic on scanout for
multiple swaps. A later trace shows the guest submitting an opaque-black
surface after `current_surface` becomes null, while default backing still
contains setup pixels and sampled power fields stay set. Later physical
trials brought the same iTunes graphic to the PinePhone panel and confirmed
Power-button wake; they do not establish a home screen or touch interaction.

The reusable source now also accepts an explicit 720 × 1440,
2880-byte-stride panel scanout and a separate 320 × 480 default CoreSurface
backing. It copies each source row at 2× scale into a centered 640 × 960
viewport, leaving 40-pixel horizontal and 240-pixel vertical margins, and
fills a null-surface frame across the entire panel. Bounds and overlap checks
precede the copy. A physical binding must provide a scanout cache-sync
callback; a CPU barrier alone cannot establish that display DMA sees cached
writes. The host pixel test, old display-service test and AArch32 cross-build
pass. The QEMU profile binds RAM scanout; the physical profile reuses the
NuttX panel scanout. Physical guest-produced frames and panel handoff are
validated in the later trial. Touch
coordinates must use the same viewport before becoming 320 × 480 guest
coordinates.

## Retained OS services and replaced hardware callbacks

The experiment retains the original AppleH1CLCD class identity, common
IOMobileFramebuffer startup, command gate, CoreSurface root, user client,
swap queue and completion routine. Before driver attachment, private staged
bindings replace Samsung hardware startup, stop, initial surface setup,
queue kick, power handling and raw-register operations. The native backend
maps the partial QEMU machine's reserved framebuffer RAM; it does not
create a Samsung register shadow or operate physical A64 display hardware.

The original CoreSurface root creates and globally registers the default
surface. An earlier capture at
`work/native-display-frame-capture-001/frame-04.png` showed the setup graphic,
but its sequence metadata points to the default surface and it did not prove
that a copied nondefault application buffer produced the image. A later
graphical-boot run ended black; analysis found the default CoreSurface's
physical-memory descriptor aliased scanout, so a black nondefault copy could
overwrite the shared backing while the default path skipped a restoring copy.
The public correction requires a separate page-aligned physical backing for
the default CoreSurface, validates both ranges are nonoverlapping, and copies
every selected surface including the default. It builds and passes the focused
host A-to-B-to-A regression.

The private copy path maps the original descriptor, obtains its virtual
address, performs the bounded copy, and releases the mapping. The capture at
`work/native-display-mapped-capture-001` verifies actual copied pixels on
scanout: sequences 3–4 show the setup graphic copied from nondefault surfaces;
sequence 5 selects the default surface and its bytes then match scanout;
sequences 6–8 retain those pixels through additional swaps. The capture ran
57.8 seconds, inputs and snapshot card were unchanged, and GDB/QEMU exited
zero. The former black result and this successful bounded capture are distinct
runs. In a separate later trace, `current_surface` becomes null and the guest
submits opaque black near 80 seconds; the default backing still contains the
setup image and all four sampled provider power fields equal 1. Later
process-aware and user-stack captures identify the specific dim path below.
Unsupported layouts remain rejected before queueing.

Staged substitutions and binary artifacts remain private under ignored
`work/`; the source checker contains only observed return-PC identifiers.
Original adapter entry shims preserve `r9` and align the stack.
The original common completion routine retains responsibility for surface
ownership and waking swap waiters. Physical VBlank, cache coherency on the
phone, comprehensive formats/layers, and complete teardown remain unvalidated.

The original implementation is tracked as `service.c`, `service.h` and
`service-entry.S` in `platform/native/pinephone-xnu-display/`. Its injected
`AhvDisplayServiceBindings` separates kernel addresses from reusable code.
The bindings now inject one-shot graphics-console claim and saved-routing
restore callbacks. The default surface does not claim the console; the first
validated nondefault surface claims immediately before copying. Provider stop
restores saved console routing only after a claim; this does not itself repaint
the display. A focused host test covers this ordering, idempotence and the
unclaimed-stop case.
The builder emits a relocatable object with only that binding symbol
unresolved. Current policy is one provider and a fixed 320x480 packed guest
surface, with an optional centered 2× physical-panel destination.
Start-failure resource unwind and restarting after stop are
known unfinished lifecycle work; this is not a production driver.

```sh
python3 scripts/build_pinephone_xnu_display.py --out work/display-build-next
```

This builds original code only and does not boot XNU. The private integration
supplies the measured ABI bindings, reserved memory and staged kernel inputs.

## Executed evidence

- Stage002, run001: 64.45 seconds, snapshot storage, QMP exit zero. The
  native provider starts, a real global surface is allocated, two initial
  submissions complete, and AppleH1CLCD registers. Original framebuffer
  clients attach, request the nonzero default surface ID, and attach a
  CoreSurface root client. This is stronger than service registration alone;
  userspace mapping and display of an application surface are still separate.
- Stage002, run002: 104.22 seconds with the same input. SpringBoard PID 15
  is replaced by PID 34, with client detachments recorded. No fatal cause is
  present in the console. The earlier main-thread snapshot was processing
  a JPEG/image asset in CoreGraphics, so it was not evidence of a display wait.
- Stage003, run003: 105.14 seconds. An original IOTimerEventSource drives
  a software frame clock with a requested 16,667-microsecond interval. It
  calls the original frame timing and Mach notification paths when listeners
  register. Logs establish those calls, not receipt by the client or physical
  VSync. SpringBoard remains PID 15 with six threads at the final snapshot.
- Stage004, run004: 107.47 seconds, using the extracted source-tracked
  service object. Provider publication, both initial submissions, timer and
  notification calls, original-client attachment and default-surface query
  recur. The runtime bindings remain private. All source hashes match the
  accepted build, and SpringBoard remains PID 15 with six threads.

All four runs exit cleanly through QMP and preserve their input files and
the same snapshot backing card. Framebuffer captures still show the XNU
console. At that stage no Apple logo or SpringBoard frame had been observed;
the later `native-display-frame-capture-001` run records the setup graphic,
and the later `native-graphical-boot-run-001` ends black as described below.

### Setup-frame and graphics-boot observations

The 77.35-second `work/native-display-frame-capture-001` read-only GDB run
uses a backed graphics pool and descriptor direction 3. Its `frame-04.png`
shows the original Connect to iTunes/setup graphic. The associated checkpoint
is sequence 5 and selects the default CoreSurface pointer; the visual result
is not evidence that a nondefault descriptor copy generated the graphic.
Other checkpoint sequences do exercise nondefault surfaces, but do not
establish a visually correct copied frame. Inputs and the snapshot card were
unchanged; GDB and QEMU exited zero.

The earlier bounded 110.46-second `work/native-graphical-boot-run-001` completed with
QEMU exit zero and identical input/card hashes. An Apple logo loaded as an
external boot image appears early; the XNU UART continues emitting after the
graphics-console claim. The final framebuffer is black. A separate
110.06-second `work/native-display-separated-run-001` used the first
nonoverlapping default-surface correction and also ended black; inputs/card
were unchanged, QEMU exited zero, and SpringBoard PID 15 (seven threads) and
mediaserverd PID 24 (fourteen threads) remained alive.

The corrected mapped-copy path is separately verified by the 57.8-second
`work/native-display-mapped-capture-001` GDB run. QMP screenshots show the
setup graphic on scanout for swaps 3–8; sequences 5–8 also show default
backing bytes equal to scanout. That run stopped after sequence 8, around 53
seconds after launch. A later trace shows `current_surface` becoming null and a blank surface being
submitted while the default backing retains the setup pixels and provider
power fields remain 1. The guest's reason for this transition is unknown.
The earlier user-requested visible run was closed; a fresh window is now
paused at sequence 5 on the setup image for inspection. None of these runs
establishes stable graphical boot, home screen or touch interaction; native
guest input is not implemented.

## Why the Mach references matter

The existing [source survey](50-xnu-source-options.md) identifies the pinned
desktop XNU trees that bracket common Mach/IOKit interfaces, and the later
darwin-on-arm tree for ARM platform concepts. The version-matched
[IOStorageFamily reference](38-xnu-933-storage-adapter-boundary.md) already
helped the storage port. The [measured ABI bridge](44-legacy-storage-completion-abi.md)
shows why interface semantics and this firmware's calling convention must
both be checked. These references guide the port; the experiment continues
executing the original Mach IPC and IOKit machinery.

The stage003 snapshot has a more specific userspace boundary: SpringBoard's
VolumeControl initialization enters Celestial's AVSystemController and waits
in `FigMovieClient_Register` through `mach_msg`. A mediaserverd process exists.
A separate SpringBoard thread has a CoreGraphics fill-function PC but no
reliable caller chain. Neither snapshot alone proves a permanent wait.

A read-only exit breakpoint subsequently records an earlier mediaserverd
instance exiting with raw wait status 10 and a replacement process existing.
It observes no SpringBoard exit before its 130-second debugger deadline.
The run closes QEMU cleanly with unchanged inputs.

A second breakpoint run captures the exit in 88.72 seconds: the caller is
the original signal-exit path, and the wait status is SIGBUS according to
Apple's [signal declarations](https://github.com/apple-oss-distributions/xnu/blob/xnu-1228/bsd/sys/signal.h).
Task-checked saved user registers identify `MeCCAAudioDevice_CoreAudio::init`
at offset +0x90. It dereferences a null object loaded from the device's +0xc8
field after device-list/listener initialization. The saved caller chain runs
through MeCCA mixer setup and Celestial's media-server startup. A simultaneous
task snapshot in stage004 independently finds mediaserverd at the same fault.
SpringBoard is then running elsewhere, so a permanent RPC deadlock is not
established. The cause of the missing audio object remains unresolved.

### Device enumeration diagnostic

A subsequent 45.33-second read-only breakpoint run narrows that cause.
`AudioHardwareGetPropertyInfo` for the device-list property returns status
zero and size zero. MeCCA consequently returns a null array with device
count zero; its default-output query is not reached. Immediately before the
previously faulting access, the same MeCCA object still has a null active
device. This is a successful empty enumeration, not a failing property API.
GDB and QEMU exit zero, and every input/backing-card hash remains unchanged.
The private evidence is `work/native-audio-enumeration-001`.

Exact-binary analysis shows CoreAudio discovers `IOAudio2Device` services.
The earlier run004 kernel snapshot has the Wolfson driver still in its
startup reset path, waiting on the shared Samsung IIC command queue before
creating its child audio services. Together these identify the missing
provider boundary. They do not prove that implementing audio alone produces
a graphical session, nor establish physical PinePhone audio support.

### MeCCA is present in original 1.1.4 firmware

A separate read-only extraction from both preserved original root HFS images
checks `SystemVersion.plist`: each identifies version 1.1.4, build 4A102.
Both contain `/System/Library/Frameworks/MeCCA.framework/MeCCA`, with bundle
version 2.1.65 and identical 1,651,300-byte executables (SHA-256
`a9bf9d2ad4c8f50b18224535fe5a4bee6b11265d04f5b3785ddad80d73a06bc4`).
The private report is `work/mecca-firmware-verification-001/report.json`.
This disproves the suggested removal in 1.1.4 and the suggested
`PrivateFrameworks` location for these images. The runtime caller chain above
also establishes active use, rather than a stale file in a modified root.
No conclusion about its eventual removal or replacement follows from this check.

The full source suite passes 9 CTests and 207 Python tests
(`work/native-graphics-handoff-tests-002.log`, SHA-256
`2744454a377130ecd6ad2f7af9f55362a1c95a145a7549831c7d680b676d6dfe`). The
[service contract](../specs/guest/native-display-service.json) and
[compact evidence](../validation/pinephone-native-display-service.json)
separate build, live service, process-fault and physical-hardware claims.

## Later integration progress

The [native audio publisher](61-native-audio-provider.md) now clears the
measured empty-device startup fault. [Graphics memory](62-native-graphics-memory.md)
records the backed-pool correction and mapped descriptor path. Multiple swaps
show the setup image on scanout. The later black frame is a measured guest
submission, not a lost copy: sequence 17 selects the setup surface, then
sequence 18 selects no surface with both swap masks `0x80000007` and opaque
black background `0xff000000`. Scanout becomes 320 × 480 opaque-black pixels,
while default backing retains the setup image and the four sampled display
power fields remain enabled. The private capture exits GDB and QEMU normally,
preserving all 11 input hashes. The [repeatable frame checker](../scripts/check_native_display_blank.py)
and [compact result](../validation/pinephone-native-display-blank.json) verify
that particular run's pixels and submission. A separate process-aware capture,
`work/native-display-blank-caller-001`, follows the original kernel's current
thread to its reciprocal task/process pair. SpringBoard PID 15 makes all
observed post-startup swaps, including the first black one. A saved user
stack for that submission passes through IOMobileFramebuffer's swap method
and LayerKit's `_LKDisplaySetEnabled` render path.

`work/native-screenblank-caller-001` then breaks on the original LayerKit
`LKPurpleServerSetScreenBlanked` method. The blank request has argument 1,
followed 0.521 seconds later by the first null-surface, opaque-black swap at
sequence 17. Two visible swaps remain in flight between request and black.
Its user frames identify SpringBoard's brightness path, `SBAwayController
dimScreen:`, `relockForButtonPress:afterCall:`, and `dimTimerFired`. Original
LayerKit code changes its display state when blanked and renders black through
the retained IOMobileFramebuffer service. The [caller checker](../scripts/check_native_screen_blank_caller.py)
validates the private event ordering and exact 4A102 return-PC chain; it is
tested with synthetic negative controls. Thus the observed black result is
an intentional SpringBoard dim transition, not a lost display copy. The
45-second auto-dim and 60-second auto-lock defaults seen elsewhere in the
binary do not establish the duration of this particular timer.

The original prelinked 4A102 AppleM68Buttons service now receives polled
PinePhone Power and Volume input through its native HID dispatch. A physical
short Power press wakes the black panel to the iTunes graphic; both Volume
buttons deliver Home/menu events. See [chapter 84](84-pinephone-native-buttons.md)
for the QEMU gate, phone observations and integrity checks. No home screen
or touch interaction is established.

## Next acceptance

Real button wake is validated. The next interactive step is a native touch
path with coordinates transformed through the centered 2× viewport. The display
service's one-shot console-routing callback has a host regression test.
Audio publication and output selection are established, while timed playback
remains unsupported. Touch and the original iPhone userspace profile remain
later parts of the full goal.

## Inspecting the prototype window

The GTK frontend in the pinned QEMU source toggles input capture with
**Ctrl + Alt + G**, also available as **View → Grab Input**. Captured host
shortcuts are distinct from a guest or renderer hang. The native prototype
provides wake-button input but not touch. A sequence-5 inspection window
can be paused at an actual rendered setup frame; it is not a full
interactive phone session. No such QEMU window is currently running.
