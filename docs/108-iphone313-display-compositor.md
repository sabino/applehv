# 108. iPhone OS 3.1.3: original display consumer and software composition

On 3 October 2026, the adapted 7E18 kernel publishes its original
AppleH1CLCD/IOMobileFramebuffer consumer in the partial PinePhone QEMU model.
The shared native copy service presents SpringBoard's stock iTunes/setup
screen, including its animated emergency slider, onto the 720×1440 panel
buffer. With the original software renderer selected, the same SpringBoard
PID remains live at the 75-second and 120-second snapshots.

This advances AHV-033's Stage 4 display gate after
[physical headless userspace](107-iphone313-physical-userspace.md).
The later [Stage 4 physical and selector acceptance](109-iphone313-stage4-and-selector.md)
supersedes this QEMU-only stopping point.
The QEMU image is the setup/emergency screen. The displayed cellular label
does not establish a radio or network connection; every run has `-nic none`.
The [validation record](../validation/iphone313-display-qemu-2026-10-03.json)
pins the private candidate, captures, configuration copy and measured results.

## Shared implementation and exact bindings

The display service now accepts explicit object-layout facts. Its existing
4A102 CoreSurface contract remains the default for older callers, while the
same implementation also accepts the inspected 7E18 IOSurface contract.
No second display implementation or GPU register model is introduced.

The exact original kernel hash selects offsets, ARM/Thumb callback states,
virtual method slots and their original targets in
[native-bindings.json](../specs/guest/native-bindings.json).
[The validator](../applehv/display_bindings.py) rejects incomplete records,
overlapping fields and method slots. Before private integration, every
original method value must match through a bounded image reader. The shared
[builder](../scripts/build_pinephone_xnu_display.py) emits a checked binding
header and verifies exports, unresolved symbols, source stability and the
absence of SIMD instructions in the relocatable Thumb object.

Important ABI differences include IOSurface's memory descriptor and optional
device argument, its dimensions/format/allocation fields, the object release
slot, the display's swap queue and default source rectangle, and the second
memory-validation method. The original Samsung gamma method is unsupported
by the native implementation and returns the existing unsupported status.
The host fixture exercises both explicit layouts and the legacy default,
including geometry, surface bounds, queued completion, console ownership,
blank/wake and brightness.

## Publication and compositor failure

The headless device tree deliberately omitted the Samsung ARMIO publisher's
compatibility property. Simply adding a CLCD child under that unpublished
parent produces no display; adding it at the root instead produces the wrong
provider class. The working private tree restores the original ARMIO match
and its original `no-clock-gate`/`no-power-gate` properties, then adds a CLCD
child containing only name, device type, compatibility and phandle.
The reviewed parent start/publisher skips Samsung gate callbacks in this
configuration and publishes the original AppleARMIODevice provider. No stock
CLCD register, IRQ or GPIO dependencies are carried into the native service.

The display payload occupies `0xc0802000..0xc0808000`; the separate input
region is `0xc0809000..0xc0810000`. Timer code and the sealed recovery helper
between those regions are preserved. A preliminary private integration had
used the input region for display; it is retained as a rejected alternative
and is not the combined candidate.

With default compositor selection, the display reaches 293 swap completions,
756 frame notifications and nonzero pixels, but SpringBoard repeatedly
crashes. Nine recovered reports agree on a null hardware-context access in
MBX2D at address `0x48`. A present counter alone therefore did not establish a
working compositor.

The inspected QuartzCore image already provides a software renderer. A new
private root/disk copy sets these ordinary SpringBoard launchd environment
variables:

```text
CA_ENABLE_MBX2D=0
CA_ENABLE_OGL=0
CA_AUTO_ENABLE_OGL=0
```

Only `System/Library/LaunchDaemons/com.apple.SpringBoard.plist` changes as a
guest file. Its existing allocation is sufficient; the private image edit
also updates that file's catalog length. Original executable files and
signatures are unchanged. The original root and disk copies remain intact;
GPT, data and every byte outside the root partition are preserved. A
read-only filesystem check exits 0 without changing the configured root.
This configuration is installed only in the isolated QEMU work copy.

## Executed evidence and remaining acceptance

The configured `minimal-clcd1/run3-software` boot runs for 120.464 seconds.
SpringBoard PID 26 has five threads at 75.016 seconds and nine at the final
snapshot. The final display state reports 347 completed swaps, 234 frame
notifications, 6,075 timer ticks and zero rejected swaps. The storage worker
is drained: all 323 accepted operations finish, no write fails, and physical
writes remain disabled. The logical disk hash is unchanged across the boot.

The subsequent `run4-frames` capture reads the default surface and panel RAM
through the owned VM's local debugger, briefly pausing and resuming it.
The third source image contains the readable 320×480 setup screen; the panel
copy is centered and enlarged 2×. The emergency slider changes between
captures. These are captured guest pixels, not a synthetic UI or a photograph
of the physical panel.

A separate combined candidate places the QEMU-only native button adapter in
its assigned input slot and adds the stock root-level buttons provider with
its Samsung GPIO/IRQ dependencies omitted. All display and button method
preimages are checked; only the two button slots are added to the display
kernel, and the timer/sealed recovery bytes remain identical. Native battery,
USB-current changes, touch and diagnostic automatic-wake behavior are absent
from this candidate.

In `stage4-combined-owner1/qemu-profile/run3-home`, the poller starts and the
guest reaches idle blank. One synthetic Home tap writes only the native
diagnostic input variable, then restores it to zero. The original HID path
records usage `0x40` down/up on page `0x0c`; display sequence 268 wakes with
backlight level 189, then accepts SpringBoard's brightness request. The
post-event panel capture shows the readable setup screen again. The complete
120.431-second run has no fatal panic and preserves the logical disk hash.
This establishes a QEMU button-to-original-consumer wake path, not physical
button execution or touch/unlock. An earlier replay timed out before the
graphics-console claim and made no writes; its retained failure led to
waiting for actual display/idle notifications instead of assumed boot time.

The configured run still has no `BOOT_TIME` marker. Its initial root preen
diagnostic, successful full read-only root/data checks and launchctl warnings
remain in the UART log. Handled undefined-instruction and data-abort trace
events are retained; an absence of a fatal panic is not an absence of CPU
exceptions. The bounded snapshots do not prove indefinite stability or
complete app coverage.

At this QEMU checkpoint, the shared-source checks passed 48 CTests and 532 Python tests, including five
display metadata/guard tests and five builder/layout checks. The latter cover
both exact kernel builds and six host service variants: legacy default,
explicit 4A102 and explicit 7E18, each in RAM and panel geometry. Repository
audit and whitespace checks pass. These host checks do not extend the QEMU
or physical execution claims above.

The later physical candidate retained a full 1 GiB pre-change rollback,
installed the software-renderer/English image only in the isolated 3.1.3
window, exercised the original display and input consumers, and rechecked the
M68/N45, GPT and 3.1.3 hashes. Those results are intentionally kept in the
separate Stage 4 record; this chapter remains the evidence for the preceding
QEMU compositor milestone.
