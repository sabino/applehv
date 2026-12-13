# 19. Local validation report

Updated: 7 October 2026. This report describes the delivered source tree and local experiments.

## 7 October 2026: exact sensor mapping preflight

The source suite passes 65 CTests and 757 Python tests, zero skips. The
optional guard translates all five sensor pages and each table alias before
reading it, then checks exact PA, RW/execute permissions and Normal memory.
Real A53 QEMU instruction fixtures verify IRQ/FIQ/PAR restoration, with no
map, cache or clock writes. Disabled legacy/default objects and the full
accepted input remain byte-identical. Physical mapping, raw samples and
parent shutdown CLEAN_STATUS still require separate runtime evidence.
[Guard checks](../validation/pinephone-sensor-span-guard-2026-10-07.json).

## 7 October 2026: physical EP0 trace and parked series

The final 1 ms trial retains 192 genuine observation rows: an 18-byte FIFO
copy, descriptor/status commands and subsequent reset latches without TX ACK.
Nine final events overflow, so the first PIO failure is unknown; DATAEND guard
rejection remains a hypothesis. Enumeration fails. All three cadence-series
trials are parked. Automatic Jumpdrive recovery takes 154.059 s; all 12
protected intervals and 557 boot files pass readback/filesystem checks. UART
is released, automount resumed, and normal profiles remain unchanged.
[Physical decoder](drafts/7e18-usb-ep0-physical-trace-run1.md),
[trial and recovery](../validation/pinephone-usb-enumeration-2026-10-07.json).

## 7 October 2026: bounded EP0 trace and finite sensor wrapper

The complete source suite passes 65 CTests and 754 Python tests, zero skips,
and audit passes. Optional EP0 diagnostics retain only existing observations
in a bounded RAM buffer and dump once outside the command gate. Default-off
USB objects and the complete flat remain byte-identical. The 80,793-byte trace
payload fits its existing slot; host staging/publish/restore pass. No new
physical result is claimed. The finite sensor wrapper separately passes clean
stop admission and exact native linkage; a live mapping guard is still needed.
[USB trace checks](../validation/pinephone-usb-ep0-trace-2026-10-07.json),
[sensor wrapper](../validation/pinephone-sensor-parent-wrapper-2026-10-07.json).

## 7 October 2026: fresh legacy QEMU regression frontier

A fresh run of the accepted watchdog-off payloads reaches root, stock display,
manual Camera interface publication and `MACH Reboot`, without panic or replay.
Its strict result fails because launchd `BOOT_TIME` is absent. The entire backing
window and input assets rehash unchanged. Both captures launch the same initial
services; later launchd logs rule out total console loss, but emission versus
individual log delivery remains unknown. Three actual missing-marker boots are
parked. No acceptance gate, guest text or original profile was changed.
[Fresh result](../validation/pinephone-daily-profiles-2026-10-07.json),
[read-only localization](drafts/4a102-qemu-boot-time-frontier.md).

## 7 October 2026: physical FIFO repair and protected recovery

The guarded 1 ms FIFO-repair trial receives three real resets and three SETUPs,
but no IN acknowledgments or laptop enumeration. A retained outer UNSUPPORTED `-3`
stops polling; I/O cleanup `-5` is preserved. Automatic Jumpdrive recovery
takes 154.067 s, with no panic or buttons. Full readback passes all 12 protected
intervals and 539 boot files, clean filesystems and reserved exclusions; UART is
released and automount resumed. The next discriminating gate is a bounded
trace using existing observations, before any protocol change.
[Trial and recovery](../validation/pinephone-usb-enumeration-2026-10-07.json).

## 7 October 2026: held-SETUP hardware flush repair

The combined suite passes 65 CTests and 748 Python tests with zero skips,
including the new trial-admission and partial PMGR fixtures. Audit passes.

The fixture now models primary-documented EP0 FLUSHFIFO behavior: it clears
both received and transmit packet-ready state. The old native adapter fails
that counterexample. A guarded cancellation of obsolete software work now
preserves the fresh held SETUP without CSR0 or IRQ writes. Inconsistent
states fail closed; nine focused tests and the exact-build ARM closure pass.
Hardware enumeration remains unproved.
[Repair evidence](../validation/pinephone-usb-ep0-2026-10-07.json),
[diagnosis](drafts/7e18-usb-ep0-hardware-flush.md).

## 7 October 2026: QEMU-only partial PMGR publication

The original exact-build provider publishes and removes the previous Samsung
management-register abort. Timer IRQ/returns reach 243/243 and stock thread
changes 57 in one diskless run. Stock startup now panics because
`AppleM68Buttons` cannot instantiate `function-button_hold`. Five focused tests
pass; CPUIdle setup/WFI through this provider was not reached. The normal
Darwin banner, clean reset, root and launchd remain unaccepted. Original inputs
are unchanged; no phone, network, CPU clock or userland changes.
[QEMU evidence](../validation/ios6-10b500-qemu-2026-10-07.json),
[partial provider](drafts/10b500-pmgr-publication-progress.md).

## 7 October 2026: native USB timer cadence measured

A targeted 1 ms workloop request produces 12,236 real callbacks. Later
intervals are mostly below 2 ms but 1,807 are at least 5 ms; the maximum
gap is 110.269 ms and maximum poll duration 15.573 ms. Seven real resets,
six SETUPs and stock descriptor/status submissions still give zero IN ACKs
and no native laptop enumeration; error -71 persists. No cadence guarantee
or pairing claim follows. Timer cancellation/detach retains references until
reset. Automatic recovery takes 154.024 s; all 12 protected intervals and
521 boot files pass checks, with UART released and automount restored.
[Physical cadence](../validation/pinephone-usb-enumeration-2026-10-07.json).

## 7 October 2026: physical display elapsed baseline

The guarded timing-only eMMC COW trial records 128 source presentations and
passes launchd/display/battery/touch-client UART gates. Later 64 idle frames
average 4.792 ms source reads and 7.814 ms CPU expansion, 12.694 ms total.
Sampled pixels barely change, so no animation/compositor-speed acceptance.
Automatic recovery takes 154.060 s; all 12 protected intervals and 503 boot files
pass readback, filesystem and exclusion checks. Automount resumes. Cache
policy and CPU clock are unchanged; complete live aliases remain unknown.
[Physical baseline](../validation/pinephone-display-timing-2026-10-07.json).

## 7 October 2026: optional display timing and EP0 status safety

The combined suite passes 65 CTests and 741 Python tests with no skips.
An optional display diagnostic measures elapsed source-copy, CPU expansion,
scanout synchronization, completion and inter-presentation gaps. Disabled
4A102/7E18 native objects remain byte-identical. The exact accepted 7E18
display binary also rebuilds identically; host staging/restore checks pass.
Cache policy, CPU clock and Apple userland text remain unchanged. Physical
timing and current source-alias proof are separate gates.
[Graphics evidence](../validation/pinephone-display-timing-2026-10-07.json).

EP0 zero-byte status completion now additionally requires genuine DATAEND
clear; a synthetic counterexample verifies that a held status cannot apply
the deferred address. An opt-in normal-workloop timer requests 1 ms polling
and retains safe cleanup/lifetime behavior. The later physical cadence trial above measures real gaps and still fails
enumeration; no pairing has been attempted.
[USB evidence](../validation/pinephone-usb-ep0-2026-10-07.json).

## 7 October 2026: third USB trial and complete recovery

The repaired adapter accepts stock 18-byte descriptor and zero-byte status
submissions. Linux advances to descriptor read/all, but error -71 persists
and native IN ACK/full enumeration remain unproven. Automatic RTC/watchdog
recovery takes 154.105 seconds; no panic or button intervention. All 12
protected intervals and 485 boot files pass readback and filesystem checks,
with unchanged M68/N45/photos/full 7E18 window and automount restored.
Physical USB attempts are parked after three trials. Status/address ACK
predicates and normal-workloop cadence are the next offline gates.
[Trial and recovery](../validation/pinephone-usb-enumeration-2026-10-07.json).

## 7 October 2026: bounded USB PHY preparation and daily UART checks

The first native FS transport starts stock Mux/PTP and reads back soft-connect,
with measured VBUS and 62 descriptor bytes, but no laptop device or real bus
reset/SETUP. Automatic RTC/watchdog recovery and protected storage checks pass.
Original PHY serial initialization completes on hardware and receives eight
real bus resets plus twelve SETUP packets. Stock GET_DESCRIPTOR is rejected;
the laptop records errors-32/-71 and enumeration remains unaccepted. Exclusive
CCU admission and sticky reset-lifetime ownership remain enforced. All 65 CTests and 731 Python tests pass with
no skips, plus audit. No userland text, CPU clock or PMIC tuning changes.
[PHY preparation](../validation/pinephone-usb-phy-serial-2026-10-07.json),
[physical USB frontier](../validation/pinephone-usb-enumeration-2026-10-07.json).

The accepted 7E18 configuration and new M68/N45 daily COW siblings reach
stock launchd, presenting display, battery and enabled touch clients. All three
recover without buttons. The watchdog-off daily menu directories are now
installed with router-last publication and verified readbacks; post-USB recovery
passes 12 protected intervals and 467 files with unchanged OS bytes. No production
entry was booted unattended. New visual/Camera/halt acceptance remains pending.
[Daily evidence](../validation/pinephone-daily-profiles-2026-10-07.json).

## 7 October 2026: USB control-transfer adapter repair

The exact stock sender aborts EP80 before submitting its current descriptor.
A negative fixture reproduces our adapter discarding the new SETUP; the fix
preserves that transaction only during stock dispatch while retaining genuine
replacement/reset/abort behavior. Local cancellation now maps to stock
`0xe0004050`, which the measured completion path ignores, instead of the
incorrect `0xfffffff9`. Standard GET_DESCRIPTOR uses zero timeout. No speed or
timeout guard is weakened. The combined suite passes 65 CTests and 737 Python
tests with no skips, plus audit. The new trial's accepted input rebuild is
byte-identical and host staging/restore checks pass. Hardware enumeration
remains a separate gate. [Repair evidence](../validation/pinephone-usb-ep0-2026-10-07.json).

## 7 October 2026: QEMU-only 10B500 GPIO publication

An original exact-build adapter verifies A64 PH4/PH11 PIO state and publishes
stock function-provider/named-controller identity with a locked readback.
Timer IRQ/return and thread progress continue. The next genuine fault is a
Samsung performance-controller read at physical `0xbf100010`; no register
stub or device-tree pruning hides it. Legacy GPIO clients/EINT, the normal
Darwin banner, root, launchd and clean guest reset remain unaccepted. Six
focused tests pass. Inputs are unchanged and no physical storage is attached.
[QEMU evidence](../validation/ios6-10b500-qemu-2026-10-07.json),
[implementation and failed attempts](drafts/10b500-gpio-publication-progress.md).

## 7 October 2026: eMMC Camera acceptance and complete loader handoff

The owner accepts the corrected SD-absent 7E18 eMMC COW trial: live preview,
shutter/thumbnail, photo opened in Photos and complete Power-slider poweroff
that stays off. Continuous UART remains active through the owner's reply and
records clean Camera cleanup, stock RB_HALT, native storage drain and PMIC
poweroff, with no cs_invalid_page marker. Its new photo is RAM-only; earlier
durable-photo acceptance remains separate. Reinserted SD U-Boot 2020.07 and
its unchanged router boot Jumpdrive, confirming the preserved override.

Both loaders execute the identical original native-RSB snapshot Image. Each
captures all 46 PMIC registers and 102+5 clock/GPIO records; five gated inner
display words are explicitly unavailable. The complete diff has 26 changed
records. Analog adoption handles Tow-Boot's enabled 2.8 V Camera supply;
compiled observed-state fixtures also cover SD's disabled supply and preserve
unowned GPIO/PMIC fields. MMC2/USB lease fixtures preserve the differing DMA
bits; existing masked display/touch/TWI1/battery policies account for the
remaining installed-driver fields. CPU voltage/unknown clock lane, future
Wi-Fi, Type-C/HSIC and vibration state remain unowned. USB enumeration and
stock rotation are unaccepted separate gates.

The single SD source recovers automatically by WDOG/RTC F in 25.589 seconds,
without buttons or a second source. UART closes acknowledged with SSH exit
zero. Post-Camera and post-SD recovery each pass 14 protected intervals and
265 boot files, unchanged OS/SD bytes and clean 7E18/FAT; the unchanged N45
root retains its documented baseline dirty bit. Automount is restored.
The final source passes 65 CTests and 700 Python tests without skips, plus
repository audit. Both standalone probe budgets are consumed; no further
runtime change or hardware write follows the comparison. Daily-profile
promotion and both legacy SD-free menu tests remain pending.
[Full comparison and ownership](120-pinephone-firmware-handoff.md),
[numeric record](../validation/pinephone-firmware-handoff-diff-2026-10-07.json).

## 6 October 2026: eMMC Camera rejection and full handoff comparison

The diagnostic eMMC trial records DLDO3 already enabled at a programmed
2.8 V; Camera rejects its existing off-state preflight before acquiring
hardware. The corrected cleanup reports success separately from that startup
error. Continuous UART captures the owner test, stock sync/unmount, zero busy
buffers, native drain and the AXP803 poweroff request. Complete physical
poweroff remains unconfirmed. Subsequent eMMC Jumpdrive recovery passes all
12 present protected intervals, 229 boot files and FAT/HFS checks; automount
is resumed and exports are read-only. Camera preview remains rejected.

Before changing adoption policy, the owner requests a full comparison under
Tow-Boot 2023.07 and SD U-Boot 2020.07. The original pre-initializer reader
covers all 22 regulator outputs, charger/current-limit state, native-block
clock/reset state and GPIO muxes. It makes no PMIC, clock/reset/mux or storage
writes. Synthetic decode/RSB fault tests, deterministic cross-build and guarded
host stage/restore pass; 65 CTests and 690 Python tests pass with three optional
skips. Physical snapshots, their diff and driver normalization are pending.
See [Chapter 120](120-pinephone-firmware-handoff.md).

## 6 October 2026: approved AHVBOOT growth installed

The 1 GiB host FAT32 candidate preserves all 215 current file contents, paths,
attributes and the volume UUID, passes fsck and has 899.75 MiB free. Actual
AHVBOOT had 5.66 MiB free before the migration. Read-only inspection backs up its old FAT, GPTs,
boot prefix and the entire populated 1,127 MiB gap. Ext4 backup groups support
old Linux remnants. The plan overwrites only 896 MiB of that backed-up gap,
adds reserved M68/7E18 GPT entries and extends the scoped no-automount rule.
Six GPT sector writes and exact rollback pass host simulation and independent
sfdisk validation; udev syntax and unchanged live read-only preflight pass.
The owner approved the sealed plan and installed/reloaded the scoped host
rule. The exact FAT and six GPT writes pass individual readbacks and fresh
14-region recovery after read-only USB re-enumeration. All protected OS bytes,
microSD and the remaining gap match; all 215 file contents/attributes and the
volume UUID remain unchanged. Both GPT CRCs, independent sfdisk and FAT fsck
pass; reserved entries 4/5 have runtime ignore properties. The unchanged
selector boots from FAT32 and selects 3. The owner accepts lock/home, touch
and Power-slider shutdown of the retained enlarged-RAM 7E18 COW trial.
Its hand capture records clean stock unmount, zero busy buffers, successful
native drain and PMIC poweroff. Boot and hand captures are separate; a
continuous full-boot capture is not claimed. Fresh post-hand recovery now
passes all 14 intervals, all 215 files/attributes and FAT/HFS checks; the
complete FAT also remains byte-identical. N45/M68 routing and production
promotion remain pending. Staging guards include reserved entries 4/5.
64 CTests and 666 Python tests pass, with three optional skips.
[Exact review and execution](118-ahvboot-growth-review.md).

## 6 October 2026: early trial watchdog recovery

An initializer-only intentional stall on the real phone resets automatically
to Jumpdrive. Continuous UART records recovery 22.165 seconds after source,
without XNU or an iOS filesystem mount. The early adapter preserves boot
registers and the kernel-timer adapter preserves the original signal ABI,
never reloads a short shutdown reset and has no runtime deadline. Seven
explicit original CPU/C checks pass; 64 CTests, 659 Python tests (two optional
skips), audit and scoped immutable-COW 1.1.4 boot/reboot pass. The latter uses
an explicit synthetic inherited watchdog state, separately from the physical
initializer proof. The owner now accepts the M68 iPhone 1.1.4 trial: manual
Camera, no replay, battery/charging and complete Power-slider poweroff.
Continuous UART covers the test; full read-only recovery passes all 14 regions
with unchanged protected storage and automount restored. The N45 owner hand
checks and its separate protected recovery also pass. The independent 7E18
battery-only hand gate now passes icon/charging and complete poweroff, with
continuous UART and unchanged protected recovery. The corrected enlarged-RAM
trial now passes owner touch/battery/Camera/Photos checks and all 14 recovery
intervals. Its owner-reported shutdown has no UART halt marker; Jumpdrive is
confirmed by a later probe. Ordinary restart of that relocated profile and
production promotion remain pending.
See [Chapter 117](117-trial-boot-watchdog.md) and the
[receipt](../validation/pinephone-trial-watchdog-2026-10-06.json).

## 7E18 unpublished USB and sensor foundation, 5 October 2026

The combined tree passes 59 CTests and 593 Python tests with no skips. Original
finite USB queues and retained-ownership teardown fixtures pass; the exact
base-ABI USB probe and standalone raw MPU diagnostic cross-link without
undefined symbols. Runtime guards separate immutable code/vtables from live
metaclass initialization. A temporary AHVBOOT trial passed two physical construct/dispose cycles, with
constructors/deletions 2/2, class counts 0/0 and no owned resources. Publication,
MUSB enumeration and pairing remain untested. Sensor open returned `-4` and
cleaned up without samples; identity/axes and stock rotation are untested.
The early completion reboot stalled before MACH Reboot and required owner
reset; full read-only recovery proved an unchanged 1 GiB image, clean root/data,
protected intervals and all seven image hashes. Automount was restored.
The accepted 3.1.3 profile and its disabled timed watchdog remain unchanged.
[USB gate and evidence](112-iphone313-usb-device-mode.md).

## 7E18 clean poweroff acceptance, 5 October 2026

The owner accepts actual clean Power-slider poweroff after rebooting and
choosing 3.1.3 in the selector. Continuous UART captures two successful final
halt sequences: Camera cleanup, charging-budget restoration and authoritative
storage drain pass before AXP803 OFF_CTRL `0xc3`. Camera closes after the selector
boot report zero restoration failure masks; no panic or signing failure appears.
Live profile16 files match the staged hashes. Full read-only 1 GiB recovery
passes all 14 intervals and preserves every byte outside private 7E18 data,
including root/M68/N45/GPT. Root/data retain clean bits and pass fsck zero
without repair. All six earlier image hashes match; a fourth 1600×1200 JPEG
decodes. The original rollback remains retained and rehashed. UART closes with
acknowledgement before recovery; udiskie/gvfs are resumed. Timed watchdogs
remain disabled and CPU clock unchanged.

The combined halt/sensor tree passes 57 CTests and 575 Python tests, no skips,
and audit. Sensor publication is compiled off; real identity/axes and rotation
remain untested. AHV-036 USB is the main track, with sensors parallel and camera
speed paused. AHV-046 tracks the owner's selector blinking video. USB enumeration,
pairing and libimobiledevice services are not yet established.
[Halt evidence](111-iphone313-native-halt.md),
[compact receipt](../validation/pinephone-iphone313-halt-2026-10-04.json).

## 7E18 camera checkpoint, 4 October 2026

This dated checkpoint precedes the accepted native-halt retest above.

The clean original kernel providers now support stock H1ISP YUYV preview,
stock-sized stills resampled from real VGA capture, and a compressed JPEG
IOSurface through the stock AppleJPEGDriver user client. Zero Apple userland
text words are changed. Independent host decoding, ownership/error cleanup,
both camera build bindings and native cross-links pass. QEMU publishes both
providers. The owner accepts the corrected clean profile15 on the PinePhone:
preview, shutter, thumbnail and photo opening in Photos work, with slow
operation. That hand test occurred after the prior UART capture expired; no
successful Camera trace is claimed. The owner reopened the photo after reboot;
private-data readback contains three independently decoded 1600×1200 JPEGs and
three 320×480 PNG screenshots. No pre-reboot JPEG readback exists, so byte-identical
reboot persistence is not claimed. The earlier profile14 thumbnail failure, empty Camera
directories and two successful stock JPEG IPC encodes remain historical evidence.

The earlier 14-word diagnostic booted through normal AHVBOOT/source on the
phone and published H1/sensor services. No Camera request or `cs_invalid_page`
was captured; execution of the modified Camera path was not observed. That
installer now requires explicit diagnostic selection and is excluded from
the clean candidate. Signing checks remain active.

`make test` passes **56 CTests and 562 Python tests, none skipped**. A fresh
1.1.4 QEMU regression mounts root, validates AES, starts the original display
provider, reaches `BOOT_TIME`, reboots cleanly and preserves its disk. Its
broader checker is false because Camera publication and a display user-client
marker are absent; interactive UI is not claimed. The full 1 GiB rollback is
retained. Clean profile14 root/data recovery copies pass fsck and retain the
clean bit, with root unchanged; full 1 GiB readback proves all bytes outside
private data unchanged, and M68/N45/GPT hashes match. Corrected profile15 is
staged through normal AHVBOOT and has owner Camera and reboot-persistence acceptance.
The fresh reboot capture reaches RB_HALT, then reports camera power restoration
error -7 and a panic; CSI, standby and guards pass. No signing failure appears
in that capture. Shutdown remains open. Post-run data fsck exits 0 but its clean
bit is clear after forced reset. Genuine host fsck repair and bounded readback
verify a single 512-byte private-data header write; all six image hashes survive
the repair. The final recovery receipt passes, with unchanged root/M68/N45/GPT.
PNG saving is established; the exact physical button-edge sequence is unrecorded.
The owner's next order is shutdown, native USB/usbmux, then USB networking.
Camera speed work is paused and CPU clock unchanged. Exclusive UART capture
must be active before any manual test and closed explicitly before recovery.
The phone is in Jumpdrive with read-only exports and automount resumed. Timed
watchdogs remain disabled.
[Full scope and candidates](110-iphone313-camera-port.md).

## Current accepted checkpoint, 30 September 2026

The physical N45AP 4A102 system has user-confirmed touch/unlock, synced offline
Photos pinch, Settings brightness with a visible minimum, Power blank/wake
and Volume Down screenshots. Trial 18 returned through clean BSD/Mach reboot;
its full 512 MiB data copy matched the UART hash, kept the clean bit, passed
fsck exit 0 and confirmed an unchanged root. Six valid TIFF/PNG captures were
extracted. **N45 Photos hides Camera Roll, so those captures are saved but do
not appear in its gallery.** Details are in [touch](85-pinephone-touch-gate0.md),
[Photos](87-pinephone-offline-pinch-fixture.md), [brightness](88-pinephone-settings-brightness.md)
and [screenshots](89-pinephone-screenshots.md).

M68 stock screenshot saving now passes: one physical boot produces a valid
320×480 lock-screen TIFF and pixel-identical PNG, followed by clean reboot,
data fsck and unchanged protected regions. [Preference and phone evidence](97-m68ap-screenshot-preference.md).

Rear-camera exposure and a separate upright diagnostic preview now pass on
the phone: 160 captures, 159 presentations at 5.545 fps, complete restoration,
clean reboot and all eight storage hashes unchanged. The current route uses
one core; stock Camera/LKImageQueue delivery and 15 fps remain open.
[Exposure, preview and retained limits](98-pinephone-camera-exposure-preview.md).

The camera app backend now connects continuous capture and surface ownership.
Its first physical profile boot published the camera services and cleanly
rebooted with all eight hashes unchanged, but received no capture request.
The latest QEMU candidate also checks camera quiescence before BSD shutdown.
[Native backend checkpoint and limits](100-pinephone-camera-app-bridge.md).

The latest source checks pass 42 CTests, 466 Python tests and audit. The
[spinlock helper/installer](90-pinephone-spinlock-speed.md) now includes a
launch wrapper that preserves stock syscall results and installs without a
periodic PID scan. Two final original-process QEMU controls verify live EL0
exchange, clean reboot, full data fsck and unchanged roots. The physical
production session records 35 installations, beginning before the UI, with
no reported failures or heartbeat dominated by the former hot-lock site.
The user confirms working interactions and a faster feel after waiting,
but reports slower behavior immediately after boot. That startup regression
is open. The repeatable physical OFF/ON UI replays record frame gaps, actual
timer lateness and SWP rates. Mean trap rates fall 98.50–99.91% across the
four windows, but mean frame gaps show little consistent change. Startup
diagnosis, matched app-open latency and SMP acceptance remain pending. The production session also returns through clean reboot; its full
512 MiB recovery copy matches UART, retains the clean bit and passes fsck
with the root unchanged. Historical trial 19's idle median fell from 964/s to 1/s; it is not
an app-speed multiplier. [Current compact evidence](../validation/pinephone-spinlock-launch-ui-2026-09-30.json). Audio playback, Wi-Fi/modem, GPU,
full M68AP profile and systematic app/keyboard regression remain open. Earlier
sections below are dated checkpoints, not current limitations unless retained
in [the current status](51-project-status.md).

## Separate M68AP stock profile, 30 September 2026

The original iPhone1,1 4A102 root now has a separate logical GPT disk,
independent data volume and optional one-shot `M` entry. N45 boot files and
volumes remain unchanged. Original storage-window tests cover containment,
translation, capacity and write protection; old bindings require rebuilding.
The paired native reboot module uses an exported completion counter.

QEMU reaches the stock activation/emergency screen and cleanly reboots.
Complete recovery copies confirm the original root hash and data fsck exit 0.
The disjoint physical range was fully backed up, written with readback checks,
and compared against both original GPT copies and N45 root/data hashes.
The physical run reaches the stock screen; the user confirms the emergency
slider and information panel respond to touch. It records 384 frames and
returns through clean Mach reboot. Full data fsck exits 0 with the clean bit
set; full root, N45 root/data/GPT, and both boot manifests match. Six screenshot
presses save no files. Home screen and Camera Roll have not been reached.
[Compact evidence](../validation/pinephone-m68ap-stock-2026-09-30.json),
[profile](91-pinephone-m68ap-profile.md) and
[read-only activation research](92-iphone-offline-preservation-research.md).

## Isolated M68AP activation candidate, 1 October 2026

Exact-build Ghidra analysis identified two lockdownd decisions and one
SpringBoard alert decision needed for an offline, runtime-only candidate. The
public transaction implementation contains no Apple address or instruction;
private integration supplies wider image guards. `ALREADY` now validates the
mapping as well as the replacement words, and protection restoration is
verified through region readback. Fault injection covers mixed state, write
failure, rollback failure and a protection callback that falsely returns
success.

The final QEMU run installs both process patches with no suspended task,
rejection, failure, unsafe receipt or panic. Two captures show the stock lock
screen without the waiting alert. Clean reboot reaches `MACH Reboot`; the data
volume has its clean bit set and passes fsck, while the root is byte-identical
to its source. The pinned N45 boot artifacts remain unchanged. Physical
execution of this candidate, unlock/home-screen touch and Photos Camera Roll
remain open. [Compact evidence](../validation/pinephone-m68ap-activation-2026-10-01.json)
and [research](92-iphone-offline-preservation-research.md).

## Native touch timing and battery publication, 30 September 2026

The longer physical interaction run uses real 24 MHz monotonic timestamps,
records 1,476 touch frames with 470 active two-contact frames, and returns
through `MACH Reboot` to Jumpdrive after roughly 13 minutes. The user verified
app/Settings interactions. Pinch was visually unconfirmed in that run;
trial 18 below subsequently confirmed enlargement in synced Photos.
Auto-Lock “Never” survives reboot. Full data fsck passes with the clean bit
set, and the root hash is unchanged. See [touch gate 0](85-pinephone-touch-gate0.md).

The new read-only AXP803 path creates an original `IOPMPowerSource`, with
pinned factory/setter bindings and verified original SpringBoard consumption
of charging, discharging and full synthetic states. Two physical measurement
runs publish real capacity, net charging, voltage/current and external power.
Dimmed idle and short wakes retain a charging margin; the initial bright
lockscreen supplies part of its load from the battery. No valid native THS
temperature was available; no sensor or PMIC settings or CPU clocks were
changed. The normal candidate removes diagnostic wake pulses. One exact
QEMU clean-reboot gate passes; two preceding startup resets remain a recorded
limitation. See [battery/power](86-pinephone-native-battery-and-power.md) and
[compact evidence](../validation/pinephone-native-battery-power-2026-09-30.json).

## UART-requested physical reboot gate, 28 September 2026

QEMU accepts the explicit UART reboot token and reaches `MACH Reboot` with
both a timed-fallback and remote-only build. The first physical trial stopped
after UART RX. A phone-tree correction disables the incompatible Samsung
driver on real A64 UART0; the listener masks GIC SPI 32, and the nonsecure
IRQ callback can now EOI and return from unexpected IDs. The corrected
five-minute physical gate logged SPI 32 enabled before masking, survived an
unrecognized RX byte, accepted the exact reboot token and returned through
`MACH Reboot` to Jumpdrive. A full post-run data copy passed fsck with a clean
bit and the root hash was unchanged. The remote-only build additionally
clears U-Boot's inherited UART IER. It passed QEMU and one phone run beyond
the former three-minute cutoff; ten UART heartbeats kept IER at zero, an
explicit command returned to Jumpdrive, and a full data copy again passed
fsck with a clean bit and unchanged root. A further roughly 15-minute phone
run showed the Connect-to-iTunes image followed by a backlit black panel;
the short physical Power press had no effect because the button is not yet
bound to the native HID service. Heartbeats continued, and the explicit UART
reboot returned to Jumpdrive in about five seconds. A full post-run data copy
again passed fsck with the clean bit set; the root hash stayed unchanged.
The later physical frames were not traced, so the black panel's exact cause
remains open. See [the UART reboot record](83-pinephone-uart-clean-reboot.md).

## Continuing physical XNU milestone, 25 September 2026

The calibrated camera decoder corrects an earlier false Thumb/HFS
interpretation. Eleven original exception frames consistently decode
`LR_und=0xc00611dc` and `SPSR=0x800001d3`: the ARM-state faulting word at
`c00611d8` is the legacy CP15 data-barrier instruction `0xee073f9a`.
QEMU measured that original `arm_vm_init` clears A53 `SCTLR.CP15BEN`.
Restoring only bit 5 after VM setup lets original Darwin verbose text appear
on the physical panel. QEMU verifies the exact 111-byte first-line receipt;
the overexposed physical camera cannot verify each byte.

A continuing QEMU candidate returns from the first-line callback and calls
the original allocator instead of stopping in an older heap diagnostic. It
then logs a data abort at virtual `0x40000054`. The active L1/L2 descriptors
map that address to physical `0x5096a054`, inside modeled and reported board
DRAM. DFSR `0x6` identifies a level-2 access-flag fault: A53 SCTLR.AFE is
set while the legacy PTE has AP[0] clear. An isolated QEMU control clears AFE,
retains CP15BEN, and synchronizes translations. The same page tables then
permit the commpage read; the original receipt remains intact and no
synchronous abort recurs for 40 seconds. The screen remains static in that
bounded run. The same adjustment, linked from the tracked A53 helper, passes
another 12-second QEMU control. The direct route has no attached storage
drive. A later physical AFE-only run showed the same visible text and bars;
it did not establish a physical commpage read.

A 75-second follow-up attaches the immutable eMMC image with QEMU snapshot
mode; its complete hash is unchanged after the run. The native 720 × 1440
scanout contains iBoot text and color bands, while the separate 320 × 480
QEMU screen is black and UART has zero bytes. At the stop capture the CPU is
in nonsecure IRQ mode at `c066378c` with ID 30. The flat kernel instruction
is the legacy handler's unexpected-ID loop, which normally accepts SGI 1.
The nonsecure timer callback had been installed, then a later legacy
`_ml_install_interrupt_handler` registration replaced CPU+0xa4 with that
SGI-only callback. No root mount or launchd marker appears in this direct
route. See [the IRQ-frontier record](../validation/pinephone-qemu-irq-frontier-2026-09-25.json).

An isolated private kernel binding now selects a source-built combined
nonsecure handler. A 12.13-second no-card QEMU run recorded 51 timer IRQs
and 51 clock returns, preserved the 111-byte original first-line receipt
and readable commpage, and advanced to `AppleS5L8900XEdgeIC::start`. The
next Data Abort is a Samsung EdgeIC register access at virtual
`0xef6a9000` / physical `0x02a02000`. Neither SGI 1 delivery through the
new branch nor later XNU boot was observed. The source handler passed a
cross-built ABI check; the eight-byte firmware binding stays in ignored
private work. See [the IRQ-routing record](../validation/pinephone-qemu-irq-routing-2026-09-25.json).

A bounded instruction trace identifies the first EdgeIC store at
`c0495a38`, before controller publication. The staged Apple tree translates
its old child register offset to physical `0x02a02000`, while QEMU's A64 GIC
is elsewhere. The prior `secure=off` QEMU launchd route exposed inherited
low `virt` pflash at this address; that run does not prove a working EdgeIC.
An ignored private tree control omitted only EdgeIC and its direct
`h264bpd`/`prng` consumers, retaining the same pre-existing missing
`function-power_gate` phandle and introducing none. It reached the next
legacy controller, `AppleS5L8900XGPIOIC`, and faulted on its first write at
virtual `0xef6aa0c0` / physical `0x036000c0`, PC `c0492b98`. This was a
diagnostic omission, not a native GPIO implementation or userspace boot.
[The legacy-MMIO record](../validation/pinephone-qemu-legacy-mmio-frontier-2026-09-25.json)
pins both controls.

The prior CP15BEN-only candidate was staged on
eMMC with an equal-size boot script without watchdog writes. The SD selector
consumed the one-shot marker and reset to recovery `D`. During a 90-second
physical observation, Jumpdrive stayed absent and the phone showed static
verbose text and diagnostic bands until the user manually rebooted it. The
later charging icon followed that reboot. No physical root mount or userspace
execution is established. [The milestone](77-physical-first-verbose-milestone.md),
[native evidence](../validation/pinephone-native-continuing-2026-09-25.json),
[AFE control](../validation/pinephone-qemu-afe-2026-09-25.json) and
[superseded frontier record](../validation/pinephone-emmc-postvm-frontier.json)
preserve the distinct QEMU and hardware observations.

Three subsequent physical no-watchdog runs tried the AFE helper, the
combined AFE/PPI30/SGI1 callback, and finally the same bundle with a
terminal synchronous-exception painter. The first two still showed the
original iBoot/XNU lines and bands without a verified later milestone.
In the third, frame 026 showed those lines; by frame 028 a stable spatial
**Data Abort** marker replaced them. The old narrow barcode cannot provide
a trustworthy PC, DFAR or DFSR. A fourth physical run used separated bit
cells and a fixed calibration word. Projective camera decoding of a lossless
capture and five JPEG frames consistently read adjusted PC `0xc0142816`,
DFAR `0xef6b2000`, DFSR `7` and the exact sync word; every bit cleared its
contrast threshold. Ghidra and raw Thumb bytes identify the PC as a page
read in `IOBufferMemoryDescriptor::initWithPhysicalMask`. Earlier traces
show this same site can recover from demand faults. Because the diagnostic
parks at the first abort, this run does not establish a fatal mapping bug or
the cause of the continuing physical stall. The user rebooted, and the
Jumpdrive eMMC export returned. [Physical fault evidence](../validation/pinephone-native-physical-fault-2026-09-25.json)
records the four runs and their exact limits. No physical root mount or
userspace execution is established.

The focused physical-evidence and projective-decoder tests, JSON parse, repository audit and
whitespace check pass. A full `make test` began but was interrupted when
it reached QEMU guest probes, following the user's direction to test on
physical hardware only. It is therefore **not** reported as passing for
this update. The calibrated readout has since executed on the phone; its
projective decoder and independent frame checks passed. The next
pass-through exception observer is pending build and physical execution.

## Local follow-up, 24 September 2026

AHV-019 now has an original AArch64 Image-shaped serial probe. It boots on local QEMU `virt-11.1`/Cortex-A53/TCG, reads the FDT, reports EL2 and CPU ID, and parks. The resulting binary was staged into the existing 49 MiB JumpDrive FAT partition as `/Image.gz` after saving and verifying the four original boot files. The raw bootloader, partition table and eMMC were untouched. The card was flushed and unmounted. No physical PinePhone execution, real card-capacity result, display output or native XNU boot has been observed; a serial cable is needed for an N1 result. [Chapter 26](26-pinephone-boot-probe.md) and [the validation record](../validation/pinephone-arm64-boot-probe-2026-09-24.json) specify the evidence.

In the first physical attempt, the user observed a steady green LED and blank screen. The existing JumpDrive boot script already sets that LED, so the first probe's entry was unconfirmed. A second QEMU-tested build changes PinePhone LED output from green to blue immediately after FDT recognition. It was read-back verified and staged on the same card; the user confirmed the blue LED on the phone. This establishes physical execution through the GPIO write path, without a serial CPU/EL capture, on-screen output or XNU boot. [LED-stage record](../validation/pinephone-led-2026-09-24.json).

AHV-020's first local QEMU contract machine runs that same ARM64 Image with the reviewed PinePhone 1.2 DTB. Its UART reports `BOARD=PINEPHONE`, EL2 and Cortex-A53 MIDR, while QMP reports blue on and green off. Six synthetic GPIO/reset observations pass. This machine inherits QEMU `virt` RAM/GIC/timer/boot behavior and models only the A64 UART0 transmit and two LED pins; it does not boot Apple code or constitute a complete PinePhone emulator. The existing QEMU-iOS ARM build plus 13 multitouch, 55 MBX 2D and 32 MBX 3D synthetic checks still pass. [Platform contract](27-pinephone-qemu-platform.md) and [evidence](../validation/pinephone-qemu-contract-2026-09-24.json).

AHV-020's next slice aliases the GICv2 distributor/CPU interfaces at the A64 addresses. Nine synthetic contract observations pass, the earlier LED/serial CPU run passes again, and an original AArch64 EL1 diagnostic handles physical timer PPI 14 as interrupt ID 30 through those interfaces. This is QEMU-only: it does not establish a real GIC-400 implementation, AArch32 iPhone kernel compatibility or physical PinePhone interrupt behavior. [Platform contract](27-pinephone-qemu-platform.md) and [IRQ evidence](../validation/pinephone-qemu-irq-2026-09-24.json).

A subsequent original AArch32 supervisor Image also handled timer interrupt ID 30 through the same QEMU contract machine. Its guest printed the expected SVC CPSR, nonzero GIC type and `A32_TIMER_IRQ_PASS`. This is still a diagnostic with the MMU off; no Apple kernel executed and no physical IRQ was measured. [AArch32 IRQ evidence](../validation/pinephone-qemu-a32-irq-2026-09-24.json).

The follow-up AArch32 diagnostic enabled stage-1 short-descriptor translation, accessed A64 UART/GIC through a Device-mapped high virtual section, and still handled timer interrupt ID 30. This does not validate XNU's own memory setup or cache behavior. [AArch32 MMU evidence](../validation/pinephone-qemu-a32-mmu-2026-09-24.json).

The next AHV-020 run captured the actual 4A102 iPod iBoot handoff with GDB, then executed the unchanged common iPod/iPhone kernel in the partial PinePhone QEMU machine. The physical entry and virtual `_arm_init` ran with either Apple board tree. Both bounded traces stop at an unsupported ARM1176 PPMR read and its exception path. No kernel console, userspace or full iPhone/PinePhone hardware was reached. [Measured handoff and entry](28-pinephone-xnu-entry.md) and [evidence](../validation/pinephone-xnu-entry-2026-09-24.json).

The AArch32 A53 timer probe now also passes through a **FIQ** vector: GIC Group 0 with `FIQEn` delivered physical timer PPI 30 as ID 30, with increasing counter values. The preexisting IRQ variant passed again. This establishes a usable QEMU FIQ delivery path but does not attach it to XNU or validate it on PinePhone hardware. [FIQ diagnostic](32-a53-fiq-timer-route.md) and [evidence](../validation/pinephone-qemu-a32-fiq-2026-09-24.json).

The next private 4A102 staged-memory diagnostic installed an original A53 timer adapter through XNU's observed callback interface. A first build panicked on compiler-emitted SIMD; a soft-float rebuild translated the A53 callbacks, delivered one real FIQ, entered XNU's decrementer path and printed 10,739 bytes through IOKit startup. A 22-second repeat printed no more and did not translate `_rtclock_intr`. The current Samsung power node then polls registers that QEMU maps to pflash. The adapter source and a no-Apple-input builder are tracked; the firmware-specific staged-memory patch remains ignored and undistributed. This is neither userspace boot nor a complete PinePhone port. [Timer handoff](33-a53-timer-xnu-handoff.md) and [evidence](../validation/pinephone-qemu-xnu-a53-timer-2026-09-24.json).

The following private SGI diagnostic connected the deferred timer path to XNU's existing IRQ vector and CPU-signal handler. The first run took an IRQ but returned GIC ID 1022, exposing the QEMU GIC secure-style `AckCtl` requirement. With that mode enabled, an eight-second run recorded 1,539 FIQs, seven IRQs and execution of `_rtclock_intr`; serial output reached 11,162 bytes before the same Samsung power-driver polling. The tracked adapter restores FIQ banked registers and does not acknowledge unknown IDs. These are bounded partial-QEMU results with a private staged-memory patch, not iPhone OS boot, a physical GIC policy or a complete PinePhone machine. [Deferred clock diagnostic](34-a53-xnu-deferred-clock-irq.md) and [evidence](../validation/pinephone-qemu-xnu-sgi-2026-09-24.json).

The follow-up capture saved iBoot's live N45AP Apple tree. Its CPU timebase is 6 MHz, while both archived N45AP and M68AP trees declare zero. A bounded parser now reports these clock values and preserves repeated property names. The unchanged kernel still faults at PPMR with the live tree. A separately modified private staged-memory diagnostic reached `_machine_startup` and showed that the archived zero timebase triggers a clock panic; the live tree clears that particular panic but provides no UART output or OS boot. [Live tree analysis](29-live-apple-device-tree.md) and [evidence](../validation/pinephone-live-tree-2026-09-24.json).

An original AArch32 A53 probe then read the 64-bit architectural physical counter with its MMU on, observed increasing values and took timer interrupt ID 30 in the partial PinePhone QEMU machine. The runner required all three ordered counter readings and both pass markers. The QEMU counter frequency was 62.5 MHz; XNU integration, the physical PinePhone frequency and a native OS boot remain untested. [Timebase boundary](30-a53-timebase-boundary.md) and [evidence](../validation/pinephone-qemu-a32-timebase-2026-09-24.json).

A byte-preserving preparer then produced a private N45AP/A64 diagnostic tree with the measured QEMU clock and A64 UART mapping. The unchanged 4A102 kernel still faults at PPMR with that tree. A separate private staged-memory diagnostic substituted that read and the Samsung UART transmit body with an original A64 routine. It printed 239 bytes of real early XNU text through modeled A64 UART0, with no exception in the bounded run, then made no further UART progress. The traced Samsung timer/decrementer path remains unadapted. This is not a native kernel port, userspace boot or physical board result. [Console analysis](31-pinephone-xnu-console-diagnostic.md) and [compact evidence](../validation/pinephone-qemu-kernel-console-2026-09-24.json).

The QEMU-iOS host abort after the Notes graphics stall came from an idle zero byte reaching the multitouch SPI command decoder. Local patch 16 returns an idle zero without entering a command; a synthetic QTest verified zero, a known two-byte command, and another idle zero without QEMU aborting. The earlier guest 2D graphics stall and Notes text artifact remain unresolved. No post-fix interactive guest run is claimed.

An isolated 4A102 iPod data-volume setup seed now reaches the actual SpringBoard home screen. Run 048 delivered a correctly scaled QMP tap through the emulated multitouch controller; the guest read its frames and dismissed the Edit Home Screen dialog. Runs 046 and 051 exercised the 1.1.4 short MBX 2D copy/blend forms and a measured clip-rounding form in the pinned software renderer. Run 051 had 800 accepted 3D renders, no rejected 2D/3D submissions, no graphics recovery messages and no panic during its 73-second bounded test. A separate visible run 049 exposed the clip case before it was implemented and is retained as a negative observation. The QEMU changes are local commit `0561143`, tracked as patch 13; synthetic MBX suites pass 55 and 15 observations. This establishes a bounded home-screen tap through QEMU, not normal USB setup, durable data, keyboard/app coverage, iPhone firmware, or PinePhone execution. [Chapter 24](24-ipod-1g-4a102.md) records the sequence.

AHV-004's next bounded USB experiment completed a stock 4A102 device-descriptor control request. Correcting the OUT transfer-size residue made the unchanged guest queue an 18-byte IN response. The diagnostic host read those bytes from guest DMA, signalled IN completion and sent the zero-length OUT status stage; the guest acknowledged both and rearmed endpoint 0. QEMU local commit `d0ce126` and [the tracked patch series](../integrations/README.md) preserve the implementation. A fresh real guest run 032 and synthetic EP0, cable and power checks passed. `make test` passed 73 Python tests and 3 CTest cases; the source audit passed. This is one control request, not USB enumeration or lockdown access. [Chapter 25](25-legacy-device-setup.md) and [the EP0 evidence](../validation/ipod-4a102-usb-ep0-2026-09-24.json) record the boundary.

AHV-004's bounded 4A102 cable-present run 023 reached launchd, SpringBoard and lockdownd after correcting the QEMU SYSIC power-gate transition. The stock guest armed USB endpoint 0 and registered AppleUSBMux. The screenshot remained on the connect-to-iTunes setup screen. Later run 029 demonstrated a host SETUP packet being delivered to the stock guest, acknowledged by its USB driver, and followed by endpoint-0 rearm after correcting the USB core reset and VIC routing. No descriptor response or activation request was observed. Synthetic QTests passed for reset, cable, power and USB interrupt routing. [Chapter 25](25-legacy-device-setup.md), [earlier evidence](../validation/ipod-4a102-usb-2026-09-24.json) and [current USB IRQ evidence](../validation/ipod-4a102-usb-irq-2026-09-24.json) give the precise scope. The earlier visible QEMU session was closed at the user's request.

## Local follow-up, 23 September 2026

AHV-004 now boots N45AP 1.1.4 / 4A102 through XNU, root/data mounts and SpringBoard to the stock connect-to-iTunes setup screen. CLCD/TV-output fixes, MBX initialization and CPU rendering cleared the observed graphics waits. The external QEMU branch integrates the pinned MIT S5LBox renderer with bounded, atomic RAM writes. Final synthetic MBX suites pass 51 and 13 observations (each includes nine shared LCD observations); 71 Python tests and three CTest cases also pass. Fresh run 019 verifies that binary's setup screen. Visible run 018 used the preceding renderer build and has since been closed; the older prepared 3A101a home-screen regression used that build too. Read-only live inspection establishes Unactivated and SpringBoard's setup-blocking flag. No 4A102 home-screen interaction, successful respring or durable settings are claimed. [Chapter 24](24-ipod-1g-4a102.md), [setup research](25-legacy-device-setup.md) and [current evidence](../validation/ipod-4a102-mbx-2026-09-24.json) record the exact scope. The [earlier evidence](../validation/ipod-4a102-2026-09-23.json) is a historical snapshot before MBX execution.

The subsequent hello-world extension adds an AArch32 UART write through a Device-memory mapping while the MMU is enabled. Seven CPU checks and the unexpected-fault control pass, including a live run in a visible terminal. The expanded offline suite passes 67 Python tests and 3 CTest cases. [Hello-world evidence](../validation/native-hello-2026-09-23.json) records the separate run; it does not establish a kernel patch or physical boot.

AHV-019 now includes an executed original AArch32 diagnostic on QEMU 11.1.1 / `virt-11.1` / Cortex-A53 / TCG. Six entry, interworking, exception and short-descriptor translation checks pass, along with an unexpected-fault negative control. The legacy ARM1176 PPMR read raises Undefined on that model. The existing AArch64 capability probe also ran. [Chapter 23](23-aarch32-cpu-tests.md) records the experiment and its limits; [the compact record](../validation/native-cpu-2026-09-23.json) preserves results. The expanded offline suite passes 66 Python tests and 3 CTest cases. No Apple kernel or PinePhone executed in these CPU tests.

AHV-019's next static pass decoded the 4A102 kernel's `LC_UNIXTHREAD` entry at virtual `0xc00607ec` and traced the initial page-table/CPU setup into `_arm_init`. The new bounded ARM thread-state inventory has six original synthetic tests and was exercised read-only on the unchanged kernel. [Chapter 22](22-kernel-entry-contract.md) records the incomplete boot contract and Ghidra/LLVM evidence. The user-supplied card's existing files contain JumpDrive markers; its reported counterfeit capacity has not been validated. No phone boot, formatting, capacity write test or flashing was performed.

The native-port clarification is recorded in ADR-009 and Chapter 21. A scoped public-source audit found no `xnu-933` tag or ARM machine directories in the inspected XNU 1228 tree. The exact local 4A102 kernel identifies itself as XNU 933.0.0.211. Updated Ghidra MCP raw ARMv6 import, live metadata, symbol lookup and platform-function decompilation worked; search indexes remained unready. The PinePhone plan now targets a native XNU port and a preliminary removable diagnostic image. touchHLE was inspected as an ABI/test reference, not integrated. No PinePhone was accessed, no image was built/flashed, and no native kernel executed. This change adds design/evidence records only; the existing code test suite and source audit are the relevant repository checks.

The later AHV-004 preparation decrypted the authorized local 4A102 boot components and root disk, verified IMG2 header checksums, inventoried the unchanged HFSX filesystem and decoded the ARMv6 kernel with a matching Adler-32 checksum. Ghidra traced normal M68AP iBoot's first stop to an epoch check against SYSIC `0x39a00044`: expected 3, modeled 2. QEMU commit `001ca3d` exposes a startup `sysic-epoch` property while retaining default 2. With epoch 3, a bounded mixed-board run advanced to serial output and M68 display initialization. It still used incompatible N45AP NOR and empty NAND; neither an iPhone kernel nor userspace executed. The optional synthetic SYSIC integration check passed four configurations, reset/write behavior, runtime mutation rejection and two invalid startup values. Full N45AP userspace was not rerun after this change. [Preparation hashes, traces and boundaries](20-iphone-1g-4a102.md) are recorded separately.

AHV-004 began with archived Apple-hosted iPhone1,1 and iPod1,1 IPSWs for 1.1.4 build 4A102. Both container hashes matched the archive index, both `Restore.plist` files report the expected product/build, and every regular member was streamed through SHA-256 into ignored private inventories. The kernelcache is byte identical; normal-boot iBoot, LLB, DeviceTree and root DMG differ. The M68AP iBoot's S5L8900 header marks its payload encrypted, and the primary root DMG has an encrypted header. The new read-only `inspect-8900` command was exercised on the iPhone iBoot; synthetic parser tests also pass. A separate headless smoke test directly executed the plaintext M68AP **restore-stage iBEC** under the existing N45AP QEMU model with N45AP BootROM/NOR and empty NAND. It reached iBEC's recovery prompt after logging mismatched NOR security epochs. A second run accepted `radio detect` and falsely reported a radio board despite no modeled radio device. [The exact comparison, smoke inputs and boot-input boundary](20-iphone-1g-4a102.md) are documented separately. No M68AP QEMU machine, normal iPhone boot or iPhone userspace execution was established.

On an x86_64 Omarchy host (GCC 16.2.1), the pinned QEMU-iOS source was built on a local `applehv/linux-build` branch at `ce94670`, one two-file type-correction commit after upstream `501c85c4f8a3503965e38d5d4f30a02c4bc9171c`. The source working tree was clean after that commit. The resulting QEMU 6.2.50 binary has SHA-256 `225ccb2fa9b418a1131dd434482c61acf14b3f0c016792d15d28c977772b61e5`; `-machine help` lists `iPod-Touch`. Full local evidence is in ignored `work/ahv-001/`. The exact configuration and disabled optional host features are recorded in [the QEMU integration guide](12-qemu-integration.md). This establishes AHV-001 only; it does not establish firmware execution, a guest frame, or input response.

The upstream author's `n45ap_v1` release supplied four prepared inputs for an AHV-002 inventory. Their release metadata, downloaded SHA-256 values, and extraction record are retained in ignored `work/upstream-n45ap-v1-provenance.json`. The NAND directory has 133,355 regular files; the manifest is retained privately at `work/upstream-n45ap-v1-inputs.json`, and `manifest-verify` passed. Its `3A101a` label follows the upstream recipe. Hash verification establishes local integrity, not Apple authenticity or boot compatibility. The prepared storage may contain upstream modifications and substitutions; no local Apple payload modification was made.

AHV-003 then reached iBoot, the Darwin 9.0.0d1 kernel, launchd and SpringBoard in three separately prepared local runs. The user navigated the guest UI in the first two; private screenshots and serial logs are under ignored `work/baseline-run-001/` and `work/baseline-run-002/`. The first run entered `System Sleep` / `pmu go hib` and the power key did not restore the display. The second run reached Settings, selected Auto-Lock Never and logged two `com.apple.mobilesafari failed to suspend in time` messages followed by abnormal exits. This is an observed app lifecycle failure; its cause is unproven. The work NAND in the first run changed 187 existing pages and gained 10 `_new.page` files; source inputs were left intact.

The third run used local QEMU commit `bfea11e` and binary SHA-256 `4865aa328265da7c403151eb52e8a447e0ad3cefc252ce5a8854e0bbec0e50d9`. Its screenshot confirms that the SDL display opacity correction removed host text from guest white panels. An eight-second idle sample on Settings consumed 1.02 host CPU cores. The user opened Contacts and reported a hang when tapping New Contact > First Last. A screenshot shows the form still displayed without a keyboard; neither a keyboard failure mechanism nor a guest crash is established. Private evidence is under `work/baseline-run-003/`. These runs validate a prepared **iPod touch 1G** reference, not iPhone firmware or a PinePhone backend. NAND state persistence across runs remains unvalidated.

## Initial v0.1.0 validation

## Environment

Validation ran on Linux x86_64 with GCC 14.2.0, Clang 17.0.0, CMake 3.31.6 and Python 3.13.5. The environment had no `/dev/kvm`, no QEMU system executable and no connected PinePhone. No Apple firmware was supplied. Dependency bootstrap was not executed because the build container had no working external network access.

## Executed results

| Check | Result | Meaning |
| --- | --- | --- |
| GCC native build and CTest | 3/3 passed | Core contracts, synthetic lab and host reporter run |
| C contract assertions | 365 passed | Includes bounded loops over events and UART capacity |
| Clang native build and CTest | 3/3 passed | Independent compiler check of the same native suite |
| AddressSanitizer + UBSan CTest | 3/3 passed | No sanitizer failure in executed tests |
| Python unittest suite | 50/50 passed | Original synthetic parsing, manifests, isolation, CLI and traces |
| Synthetic trace repeatability | Passed | Two runs produced matching selected records |
| AArch64 freestanding probe | Cross-build passed | ELF is AArch64; guest/hardware execution not tested |
| Shell script syntax | Passed | Shell parser validation, not a remote dependency build |

The C assertion total includes repeated capacity-boundary operations, not 365 independent hardware features. The 50 Python tests use synthetic local inputs and a fake QEMU executable. They do not validate a guest boot command against a real emulator.

## Evidence files

`validation/results.json` records commands, return codes, environment, omitted tests and the probe binary hash. Text logs and two original synthetic JSONL traces are stored alongside it. Compiled binaries and generated build directories are excluded from the source distribution; reproduce them from source.

The source-tree audit additionally validates JSON documents, internal Markdown links, source identifiers, forbidden artifact extensions and the absence of falsely promoted firmware profiles. Its output is `validation/source-audit.json`. It is a hygiene check, not a complete security or legal audit.

## Not executed in the initial v0.1.0 delivery

No Apple kernel or application executed. No original BootROM chain executed. No hardware-accelerated guest ran. No PinePhone was booted or flashed. No Android application was built. The external QEMU-iOS source was not built in this environment, and the QEMU-virt probe was not run. The GitHub Actions file is supplied but was not executed on a hosted runner.

These results do not establish that 1.1.4 boots, that the PinePhone can virtualize the required privileged semantics, or that the reference recipe works unchanged on a particular Linux distribution. Those remain explicit milestones in the roadmap.

## Reproduce the local checks

```sh
make test
cmake -S . -B build-clang -DCMAKE_C_COMPILER=clang
cmake --build build-clang --parallel
ctest --test-dir build-clang --output-on-failure
cmake -S . -B build-asan -DAPPLEHV_SANITIZERS=ON
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure
python3 scripts/build_el2_probe.py
python3 scripts/audit_repo.py
```

Run the environment reporter on the actual intended host before interpreting missing capabilities. A current x86_64 report is not a PinePhone capability result.

## Power-node isolation diagnostic, 24 September 2026

The AHV-020 private N45AP 4A102 XNU diagnostic removed one Samsung power node from a hash-pinned work copy of the Apple tree and changed the boot arguments' length field. Original inputs were preserved. In a ten-second QEMU run, UART output grew to 37,465 bytes and IOKit reached the Samsung flash controller. The trace recorded 61 Data Aborts, 1,086 timer FIQs and 266 IRQs. No root mount, userspace, physical PinePhone execution or test image was observed. `make test` passed 108 Python tests and three CTest cases; `scripts/audit_repo.py` passed. [Chapter 35](35-pinephone-xnu-power-and-storage-gate.md) and the [compact record](../validation/pinephone-qemu-xnu-power-2026-09-24.json) separate this diagnostic from a native driver implementation.

## Partial PinePhone MMC0 QEMU contract, 24 September 2026

QEMU local commit `fbd4d743a9acd2b2e0f2f27fb044456533a3c211` exposes its pre-existing Allwinner SD host at the PinePhone microSD controller address. A disposable synthetic card passed 13 QTest observations, including CMD0 completion and SPI 60 pending/clear. The existing ARM64 boot Image and AArch32 timer probe passed again with this QEMU binary. `make test` passed 108 Python tests and three CTest cases; the repository audit and external source lock verification passed. No sector read, MMC2 eMMC, XNU storage adapter, root mount or physical PinePhone test occurred. [Chapter 36](36-pinephone-qemu-microsd-contract.md) and [compact evidence](../validation/pinephone-qemu-mmc0-2026-09-24.json) give the scope.

## AArch32 MMC0 sector/IRQ diagnostic, 24 September 2026

The original AArch32 probe built and ran under the partial PinePhone QEMU machine. It took GIC interrupt ID 92 and validated all 512 bytes of a known synthetic SD sector through MMC0 FIFO. The negative run changed one byte and reported one mismatched word with a rejected pass result. The sparse test cards and full logs remain under ignored `work/`. `make test` passed 110 Python tests and three CTest cases; the source audit passed. This test executed neither Apple code nor physical PinePhone hardware; no XNU block device or root mount was observed. [Chapter 37](37-pinephone-a32-mmc-sector-probe.md) and [compact evidence](../validation/pinephone-a32-mmc-sector-2026-09-24.json) record the exact scope.

The pin of Apple's `IOStorageFamily-89` open source tag verified as commit `e34c48dcd1240b0dd0f6461585893ffda3655af0`, tree `03130075131ecccf1716d6458fcc76cc3ba9b7d1`. Its bundle metadata reports version 1.5.2, matching the 4A102 private backtrace's IOStorageFamily version. Ghidra MCP located the embedded block-device and block-driver meta-class constructors, including instance sizes `0x54` and `0xd0`, and the block-device initializer's `Generic` matching property. It also located the embedded driver's provider calls for capacity and the legacy asynchronous read/write slot `0x3a0`. The latter differs from the newer attributes-pointer overload used in public 1.5.2 source. These checks do not yet establish the full ARM ABI or a driver build. [Chapter 38](38-xnu-933-storage-adapter-boundary.md) and [compact evidence](../validation/pinephone-xnu-storage-interface-2026-09-24.json) record the boundary.

## Synthetic GPT reads through PinePhone QEMU MMC0, 24 September 2026

The original AArch32 diagnostic now returns from each IRQ and reads three sectors through a small source-tracked MMC PIO transport. A 64 MiB sparse card supplies a known data sector, primary GPT header and first partition entry. The positive run saw three GIC ID 92 interrupts, matching GPT header CRCs and `A32_MMC0_GPT_PASS`. Three separate runs altered the data, header and entry; each produced its corresponding failure marker and a rejected result. The initial enlarged-handler build faulted on an FP/SIMD instruction; the final AArch32 build uses soft-float and the repeated reads pass. `make test` passed 111 Python tests and three CTest cases; the source audit passed. Apple code, IOKit partition matching, root mount and physical PinePhone execution were not observed. [Chapter 39](39-pinephone-a32-mmc-gpt-transport.md) and [compact evidence](../validation/pinephone-a32-mmc-gpt-2026-09-24.json) record the boundary.

## Private XNU storage-node isolation, 24 September 2026

The N45AP power-isolated tree contains two same-name `flash-controller0` siblings with FMC and RSECC compatible properties. A qualified byte-preserving tree editor removed both only in a private hash-pinned diagnostic copy and updated its matching boot arguments; originals were unchanged. A ten-second partial PinePhone QEMU run with a disposable synthetic SD card printed 20,494 UART bytes and stopped after an `AppleMBX` initialization line. A twenty-second run without a card stopped at the identical UART hash. Neither run observed root mount or `launchd`; XNU did not show an SD read. The with-card trace's 98 Data Aborts had 98 distinct page-stepping fault addresses, and similar faults occurred before flash-node removal, so the faults alone do not prove a flash MMIO cause. `make test` passed 114 Python tests and three CTest cases. [Chapter 40](40-pinephone-xnu-storage-isolation.md) and [compact evidence](../validation/pinephone-xnu-storage-isolation-2026-09-24.json) identify the next native driver gate and limit the claim to this diagnostic.

## Embedded 4A102 block-device vtable, 24 September 2026

Ghidra MCP read the `IOBlockStorageDevice` vtable in the hash-pinned private 4A102 Mach-O. A source-tracked virtual-to-file Mach-O mapper then verified 24 consecutive Thumb targets in the original file. Nineteen entries point to `___cxa_pure_virtual`, in the same order as the pinned Apple `IOStorageFamily-89` header. The synthetic test changes one block-size target and is rejected. `make test` passed 116 Python tests and three CTest cases; the repository audit passed. No A64 IOKit subclass, XNU block-device publication, filesystem mount or image was produced. [Chapter 41](41-4a102-block-device-vtable.md), the [ABI map](../specs/guest/4a102-block-device-vtable.json) and [compact evidence](../validation/pinephone-xnu-block-vtable-2026-09-24.json) record this boundary.

## MMC0 write persistence and live UART, 24 September 2026

The original AArch32 transport now writes a synthetic sector through CMD24, reads it back, and verifies it in a separate QEMU process. The initial read correctly rejects the unwritten sector. Whole-card hashes show that only the designated 512 bytes changed, and both verifier boots preserved the image. The baseline GPT reads pass again. `make test` passed 121 Python tests and three CTest cases, including contradictory-log rejection, truncated-card rejection and a synthetic subprocess test for live UART streaming. A separate visible private XNU run streamed 20,494 UART bytes and stopped at the prior MBX initialization line; no root mount or launchd was observed. This establishes synthetic transport persistence, not XNU filesystem persistence, physical card durability or eMMC support. [Chapter 42](42-pinephone-mmc-persistence.md) and [compact evidence](../validation/pinephone-mmc-persistence.json) record the boundary.

## Native calendar and storage completion ABI, 24 September 2026

A 71.57-second unchanged-input diagnostic established two finite 30-second IORTC waits, followed by the `disk0s1` root wait. An original read-only A64 RTC model now passes synthetic QTest leap-day/year rollover and rejected-write checks. The source-tracked original UTC reader passes host date validation and rollover tests; its freestanding Thumb adapter builds without unresolved symbols or SIMD. Private platform substitutions connect it to XNU: a five-second fixed-date run printed `1709210096` for 2024-02-29 12:34:56 UTC, initialized calendar time and reached the root wait. A separate out-of-range date run panicked before calendar initialization. No root filesystem or userspace booted. The positive run retained 98 page-stepping Data Aborts, whose cause remains unresolved. [Chapter 43](43-pinephone-native-calendar.md) and [compact evidence](../validation/pinephone-native-calendar.json) record this diagnostic.

The original storage completion bridge passes a separate guest CPU probe with ARM and Thumb receivers, split 64-bit count values, r9 preservation, a NULL action and an ordinary-EABI negative control. No Apple completion callback, real memory descriptor or loaded XNU block driver was exercised. [Chapter 44](44-legacy-storage-completion-abi.md) and [compact evidence](../validation/pinephone-storage-completion-abi.json) record the boundary.

`make test` passed 129 Python tests and four CTest cases after updating the external-source patch-count assertion for QEMU patch 20. The repository audit, whitespace check and QEMU source-tree pin verification passed. No physical phone, card or eMMC was written; all bounded QEMU processes were closed. The next acceptance is a concrete MMC provider completing a real descriptor read, followed by synthetic GPT partition discovery inside XNU.

## Native MMC block-device and GPT discovery, 24 September 2026

The original named `AppleHVA64MMCBlockDevice` now registers through the measured legacy meta-class API in a private 4A102 diagnostic. The first runs established valid class identity and MMC0 initialization, then exposed an unattached IOResources parent and a lazily unloaded IOStorageFamily dependency. Attaching to the service root and invoking XNU's existing prelinked dependency loader allows the real `IOBlockStorageDriver` to match and request data. The synchronous completion prototype completed 17 sector copies before recursive next-chunk callbacks exhausted the kernel stack. The final adapter uses a preallocated XNU thread call to deliver callbacks after the provider stack unwinds.

The final ten-second run completed 39 one-sector reads with verified controller status, host-matching sector checksums, exact descriptor copy lengths and one completion per request. XNU's `IOGUIDPartitionScheme` registered `AppleHV synthetic@1`, and BSD selected `disk0s1`. An otherwise identical corrupted-GPT card completed seven reads; GPT explicitly rejected it and the legacy FDisk driver exposed the protective MBR as `Untitled 1`. Both card hashes and all other inputs remained unchanged. No panic or Undefined Instruction appeared in the final runs; the prior 98 page-stepping Data Aborts remain unresolved. Neither fixture contains a mountable HFS root volume, and no userspace boot occurred.

`make test` passed 141 Python tests and five CTest cases. Original transfer tests cover exact multi-sector copies/completion, malformed and overflowing ranges, writes, transport failure and short descriptor copies. The freestanding build has no unresolved symbols or SIMD instructions. Evidence-checker controls reject wrong checksums, wrong/duplicate completions and incomplete negative observations. Repository audit and whitespace checks pass. All bounded QEMU processes are closed; no physical storage was written. [Chapter 45](45-pinephone-native-mmc-storage.md) and [compact evidence](../validation/pinephone-native-mmc-storage.json) record the remaining read-only, one-pending-request and partial-machine limitations.

## HFS volume mount phase and post-mount platform wait

The source-tracked disk wrapper preserves the existing iPod 4A102 HFSX volume byte-for-byte inside a new 512 MiB GPT card. The original MMC transport now reads CMD9 and checks CSD-v1 capacity; the native provider compares this with its binding before publication. A mismatched 64 MiB binding rejects the 512 MiB card without reads or service attachment. The updated 64 MiB baseline completes 39 reads, and the larger real-volume run completes 80 reads checked against host sectors, descriptor copies and callbacks. A 65-second run preserves every input and remains at the same frontier with 98 existing Data Aborts and no Undefined Instruction or panic. The separate synthetic CMD24/fresh-process readback regression passes with only its designated sector changed.

Private GDB stops and independent binary analysis verify that the real `vfs_mountroot` returned zero into BSD initialization, with a nonnull mount list. The next Apple platform call finds a valid platform object but waits in `SecureRootName` with request set and completion unset. Root-vnode installation and launchd have not occurred. The bounded mount-memory capture identifies `hfs` and `root_device`; the UART checker deliberately makes no mount claim, since its evidence only proves reads and root-device discovery. The actual AArch32 registers are read through the monitor because the AArch64 GDB packet is stale in this QEMU build.

`make test` passed 151 Python tests and six CTest cases. New controls cover CSD capacity parsing and unsupported formats, exact HFS volume size, bounded GPT layout, source preservation, no-overwrite/symlink protection, mismatched capacity, incomplete copies and malformed HFS/GPT evidence. Repository audit and whitespace checks pass. No physical storage was touched. [Chapter 46](46-pinephone-hfs-root-mount.md) and [compact evidence](../validation/pinephone-hfs-root-mount.json) state the successful mount phase and remaining platform-handshake frontier separately.

## Native IRQ registration through CPU startup

The CPU-idle reference left by power-node isolation prevented CPU interrupt enablement. An isolated tree copy takes the kernel's existing optional-idle fallback and exposes the next fault: original CPU registration overwrites the native GIC handler, causing 39,055 IRQ exceptions in 2.83 seconds. The original registration adapter preserves the requested legacy tuple while asking the original installer to retain the native handler and GIC arguments. Private staging fixes and checks Thumb hook alignment and ARM/Thumb interworking.

The corrected 20.13-second run completes native registration, CPU startup and 80 verified HFS sector reads with all input hashes preserved. It records 2,376 FIQ, 543 IRQ and 103 Data Aborts, with no Undefined Instruction or panic. Additional debugger observations establish successful controller publication, nonnull AES event-source creation, and a repeated zero return from `vfs_mountroot`. Root-vnode installation and launchd remain blocked by the platform handshake: AES now waits for `function-disable_keys` on the missing Samsung power provider. This does not implement native AES or native peripheral IRQ dispatch.

A bounded structural dependency checker finds three missing provider references before the isolated idle-property removal and two afterward; it explicitly makes no hardware-support claim. Raw-property removal preserves unrelated bytes and rejects ambiguous targets. Full verification passes 162 Python tests and six CTest cases, plus repository audit and whitespace checks. [Chapter 47](47-pinephone-native-irq-registration.md) and [compact evidence](../validation/pinephone-native-irq-registration.json) include limitations and the next acceptance test.

## Native software AES, root vnode and PID 1

An original explicit-key software IOAES service now runs on the partial PinePhone QEMU contract. The actual kernel AES routines pass six public NIST CBC cases. The service passes seven direct-operation cases: one-block encryption/decryption, unchanged read-only output on rejection, unavailable UID/GID rejection, and 8 KiB encryption/decryption across four deferred 4 KiB quanta. Failed direction and quantum experiments are preserved as controls. Original platform callback and root-prefix policy remain in force; no fused keys or derived device-key records are provided.

Read-only debugger observations show the completed platform handshake, root-vnode installation and init-loader entry. Saved task/process and exception state identifies PID 1 executing original dyld. A one-shot check proves its first-use VFP instruction completes after the kernel handler returns. Repeated stops at one hardware breakpoint were rejected as duplicate debugger observations, not evidence of a guest trap loop. A final 55.11-second ordinary run preserves all inputs and logs 10,205 sector-read completions before its final `MACH Reboot` line; the exact reboot caller remains unclassified. The preceding UART output includes the root mount listing, `mount_hfs: No such file or directory`, launchctl mount/nvram errors and an nvram `auto-boot` write failure. These prove additional original userland tools execute; a full native userspace boot and SpringBoard are not established.

`make test` passes 165 Python tests and six CTest cases. No physical storage was touched. [Chapter 48](48-pinephone-native-software-aes.md) and [compact evidence](../validation/pinephone-native-software-aes.json) distinguish cipher, direct service, debugger and extended-run results. Next acceptance is the actual reboot caller/status and repeatable init-program progress.

Original fstab inspection identifies the missing second HFS device `/dev/disk0s2`, expected writable at `/private/var`. The current diagnostic GPT contains only root partition 1. This explains the mount failure; it does not by itself identify the subsequent reboot caller.

## Native writable storage and source survey

AHV-020 now uses a bounded writable MMC provider with a mutex-protected 128-entry FIFO and a second GPT/HFS data volume. The 90-second snapshot run mounts `/private/var` and reaches launchd `BOOT_TIME` with 2,230 write records and no observed storage request failures. A file-backed run correlates 2,205 completed writes with 54 changed sectors (36 root, 18 data); its strict checker fails on a timeout-truncated final read log. Fresh-process readback and filesystem integrity are pending. No physical storage was written. See [chapter 49](49-pinephone-writable-storage.md) and [evidence](../validation/pinephone-writable-storage.json). The [source survey](50-xnu-source-options.md) records inspected candidates, without claiming any replacement kernel was built or booted.

The second file-backed boot stops via QMP at a complete log boundary. Its strict checker passes (697 completed writes, 15 changed sectors, no errors). Completed reads before any same-sector write match 53 sectors saved by the previous process (36 root, 17 data). Both HFS mounts and launchd BOOT_TIME recur. This proves the tested sector-level persistence across processes; filesystem integrity and application settings remain unvalidated.

AHV-020 now has a tested opt-in guest-RAM framebuffer scanout. Actual XNU text appears with its video-console handoff selected; a visible quiet-storage run shows both HFS mounts and launchd BOOT_TIME. This is neither a complete PinePhone display model nor a SpringBoard session. The separate serial terminal is not a duplicate of the video console. Synthetic color/dirty/default/bounds checks pass; the final source suite passes 6 CTests and 185 Python tests. See [chapter 52](52-pinephone-native-framebuffer.md).

## Native console capture and startup inspection

An original Thumb/C console tee now forwards the selected video-console character stream to the existing serial output and original video renderer. Two private headless runs capture the Darwin banner, both HFS mounts, launchd BOOT_TIME and service warnings while retaining actual guest framebuffer pixels. They exit through QMP after 90.08 and 91.42 seconds; input and snapshot backing-card hashes remain unchanged. This is not a capture of all syslog files or every print route. Minor HFS repair warnings are retained as an unresolved integrity clue. The user-visible QEMU and companion terminal have been closed on request.

A paused, read-only snapshot confirms SpringBoard PID 15 with five threads. Exact-binary analysis identifies its main thread's pthread condition/semaphore wait and a separate worker's AppleISL29003 ambient-light I2C wait. The application caller and causality remain unproven. Native CLCD/MBX startup lacks later registration/user-client opens seen in the reference; targeted startup checkpoints are ready for the next run. RootDomain attach/detach and the named missing-path warnings occur in the reference too, so they are not by themselves the global blocker.

`make test` passes 7 CTest cases and 187 Python tests. The revised builder preserves separate intermediate files and produces the same object hash used in both native runs. No physical device was accessed and no native graphical session is validated. See [chapter 53](53-native-console-capture.md) and [compact evidence](../validation/pinephone-native-console-capture.json).


## Native graphics dependencies and PinePhone display sources

Bounded startup checkpoints identify separate missing CLCD panel-enable and
Samsung bus power-function dependencies. A private unavailable-power-gating
control lets the bus finish startup and advances MBX into its reset path;
no successful renderer or native UI results. The baseline SpringBoard user
stack identifies an IOHID session initialization condition wait. Its exact
connection to the sensor worker remains unproven. Captures preserve snapshot
backing inputs and finish via QMP. See [chapter 55](55-native-graphics-dependencies.md)
and [compact evidence](../validation/pinephone-native-graphics-dependencies.json).

A byte-preserving device-tree insertion helper passes new synthetic rejection
and round-trip checks; the full suite passes 7 CTests and 191 Python tests.
[Chapter 56](56-pinephone-display-source-map.md) records pinned Apache NuttX
source and p-boot/megi references for physical display and touch work. No
upstream driver build or physical execution was performed in that survey.


## Native HID readiness control

A bounded task-page-table walk now captures all SpringBoard worker stacks.
The HID registration worker's ALS open reaches the same legacy IIC queue
wait seen in its kernel stack, before it can signal readiness. A separate
90-second control omitting only the unavailable Apple sensor node lets the
main thread and HID worker enter their event run loops. No app/framework
bytes changed. The framebuffer still shows verbose text; native rendering,
touch and sensing remain unvalidated. All runs preserve snapshot backing
inputs and exit through QMP. The full source suite passes 7 CTests and 191
Python tests. [Chapter 57](57-native-hid-startup-and-sensor.md) and
[compact evidence](../validation/pinephone-native-hid-startup.json) include
the pinned Linux STK33xx reference and next hardware-adapter gates.


## Native display-copy backend

An original bounded XRGB8888 copy core now runs in the A32 diagnostic on
the partial PinePhone QEMU machine. Guest pixel/padding/guard checks pass;
the host independently matches all 153,600 screenshot pixels. Invalid
layouts are rejected without mutation, including a tested metadata-alias
case. Final source hashes are stable and QEMU exits via QMP. The full suite
passes 8 CTests and 193 Python tests; two focused verifier tests pass again
after marker-order tightening. This is no-Apple CPU execution, not a native
XNU graphical session, physical panel or GPU validation.
[Chapter 58](58-native-display-copy.md) and
[evidence](../validation/pinephone-native-display-copy.json) define the
next original-client service/surface/completion integration gate.

## Native framebuffer service and media-server fault

The original display service adapter now executes in a private XNU
integration. It publishes AppleH1CLCD with a genuine global CoreSurface,
completes initial default-buffer submissions, services original-client
discovery/default-surface queries, and calls the original Mach notification
routine from an experimental software frame clock. The final source-tracked
object reproduces those results in a 107.47-second headless snapshot run.
QMP exit is clean, inputs and the backing card are unchanged, and framebuffer
captures still show the console. Application presentation is not established.

A read-only signal-exit capture identifies mediaserverd SIGBUS at a null
object dereference in MeCCA audio initialization. The final source integration
independently captures the same fault in the server's task state. SpringBoard
survives that snapshot; the fault's underlying device-discovery cause remains
open. Public code is original, with firmware addresses supplied privately.
The source suite passes 8 CTests and 195 Python tests. Start-failure unwind,
restart/teardown, physical panel and end-to-end notification receipt remain
unvalidated. See [chapter 59](59-native-display-service.md) and
[compact evidence](../validation/pinephone-native-display-service.json).

The subsequent 45.33-second read-only audio diagnostic records successful
CoreAudio enumeration with zero devices, a null returned device array and
the null MeCCA active object immediately before its unchecked access.
It exits GDB/QEMU zero and preserves all inputs. Original CoreAudio matches
IOAudio2Device services; the earlier kernel snapshot shows the legacy Wolfson
driver awaiting Samsung IIC completion during startup. The next gate is the
native audio-provider contract and successful media initialization. No new
application frame or physical audio execution is established.

## Native audio ring transfer

An original ring-drain core now retires only backend-accepted sample frames,
preserves pending data on backpressure and splits transfers at wrap. Host
checks cover byte order, guards, silence clearing, partial acceptance and
rejections. An actual AArch32 run on the partial PinePhone QEMU machine
passes those transfer checks against a RAM sink; the host independently
verifies all captured sample/guard bytes. The initial HMP capture failed;
the corrected structured QMP capture passes with clean exit and stable
source hashes. Final source suite: 9 CTests and 197 Python tests.

This executes no Apple code and does not implement audio timing, IOAudio2
publication, DMA or audible output. The original kernel profile and next
service gates are recorded in [chapter 61](61-native-audio-provider.md) and
[compact evidence](../validation/pinephone-native-audio-ring.json).

## Native audio publication and backed graphics memory

An original source-tracked IOAudio2 publisher executes through private measured
bindings. The actual family/user client publishes and maps a 65,536-byte PCM
buffer. A prototype debugger run verifies one CoreAudio device, default ID257
and a valid MeCCA active object; mediaserverd passes the prior null access.
The extracted public source reproduces publication/mapping in an 81.43-second
run, with 14 media-server threads, unchanged inputs/card and QMP exit zero.
Playback still returns unsupported until a timed sink exists.

A separate page-table capture identifies SpringBoard's pixel-store exception:
the user mapping targets the old unbacked Apple VRAM address. A same-length
tree relocation moves the 12 MiB pool into backed native RAM outside the XNU
allocator and scanout. The 103.93-second isolation run removes that external
abort and advances drawing, but SpringBoard restarts and the screen remains
console text. A following capture identifies a new page-permission fault;
its allocation boundary is still under investigation. This is not a native
home-screen result. The memory-layout validator rejects the old unbacked pool
and synthetic overlap/overflow cases. Full suite: 9 CTests, 206 Python tests.
No physical device was accessed. See [audio](61-native-audio-provider.md) and
[graphics memory](62-native-graphics-memory.md).


## Writable scanout and graphical boot

The next page walk identifies a read-only native framebuffer mapping. Matching
the original normal-path descriptor direction permits CPU drawing. A display
boundary capture visibly records SpringBoard's iTunes connection/setup artwork;
this is not a home-screen or input result. The source-tracked display adapter
now exposes one-shot console claim/restore callbacks, covered by a host test.
Final original-source suite: 9 CTests and 207 Python tests.

A separate 110.46-second graphical boot preloads the original Apple logo,
selects graphics mode and uses the original serial-console route. The early
screenshot shows the logo, and serial logs continue after console handoff.
The final framebuffer is black, so persistent UI presentation remains open.
All input/card hashes are stable; QEMU exits zero. No physical device is
accessed. See [graphics memory](62-native-graphics-memory.md) and its evidence
record for the distinct runs and limits.


## Mapped descriptor presentation

Separate default backing fixes source aliasing but exposes a second issue:
a 68.44-second capture retains logo/setup pixels in the source while scanout
is zero after all eight copies. The private integration now reads through an
original kernel IOMemoryMap instead of the legacy physical direct-map path.
A subsequent 57.8-second capture shows the logo in actual scanout at sequences
1–2 and iTunes setup artwork at sequences 3–8; source and scanout match at
sequences 5–8. Inputs are unchanged and GDB/QEMU exit zero. An earlier
interrupted mapped-copy run is preserved separately and is not counted as a
clean pass. A further 56.82-second capture reaches the first null-surface
submission at sequence 18. Its masks request an opaque-black background;
raw scanout is exactly black while the default setup backing is unchanged.
The four sampled power fields remain enabled. The independent checker verifies
the frame hashes and transition against the private raw capture. An independent
controlled run, `work/native-screenblank-caller-001`, captures SpringBoard's
`SBAwayController dimTimerFired` stack entering LayerKit's
`LKPurpleServerSetScreenBlanked(1)` before the first null submission. It has
two additional visible submissions in flight before its black sequence 17.
The source-tracked caller checker verifies this order and the original 4A102
return-PC chain. Separate process-aware display capture identifies SpringBoard
as the submitting task; original LayerKit disassembly shows its blank setter
drives the black surface swap. This identifies the dim path for these runs,
not a universal timeout or a working wake path. No native touch, home screen
or physical phone execution is claimed.
The latest source suite passes 9 CTests and 207 Python tests.

## Physical display and diagnostic text

Guarded FEL runs012–014 on the PinePhone v1.2a verify a real RGB/overlay pattern
and readable, changing NuttX diagnostic text. Run014's camera captures frame
counters1,5,8; its retained SRAM log records all eight updates and completion.
Watchdog/FEL recovery and restoration of the journal page pass. The portable
renderer passes host bounds/sanitizer checks; 11 CTests and 250 Python tests
pass. No storage sectors were written in these experiments. These are physical
display diagnostics, not physical XNU execution, UART reception or touch tests.
See [physical text evidence and the next handoff](68-pinephone-physical-console.md).


## Reserved physical scanout and bounded native console

Physical run017 preserves panel output through the A32 handoff with scanout
reserved at `0x47c00000`, outside the initializer heap and planned XNU arena.
It reaches stage83, records147 committed SRAM entries and returns to FEL.
The same geometry renders the real early XNU console in QEMU; an original
bounded line matcher parks after the complete iBoot-version line, with IRQ/FIQ
masked and no MMC/CLCD startup.13 CTests and265 Python tests pass; all17 NuttX
patches apply to the pinned tree. Physical XNU remains unexecuted pending the
nonsecure IRQ/timer and early UART fixes. See [chapter70](70-pinephone-native-scanout.md)
and [evidence](../validation/pinephone-native-scanout.json).


## Physical nonsecure timer and security-enabled model

The original A32 timer probe receives three ID30 IRQs on the real PinePhone,
retires CNTV/CNTP, preserves display output and returns through watchdog/FEL
recovery. Run018 records210 committed entries, no torn/missing records, and
restores SRAM. Secure readback assigns only timer PPIs27/30 to Group1. The
security-enabled QEMU model now exposes the same GIC through its secure memory
view; the positive timer test and a control clearing only PPI30's group pass.
The old display handoff regression also passes. A private bounded XNU correction
removes the measured Samsung UART initializer write while preserving console
output. XNU's clock ABI still needs conversion to the verified IRQ route; no
physical XNU execution is claimed.13 CTests and269 Python tests pass, all18
NuttX patches apply, and source-pin/audit checks pass. See [chapter71](71-pinephone-nonsecure-timer.md)
and [evidence](../validation/pinephone-nonsecure-timer.json).

## Nonsecure XNU console and first physical entry attempts

An original Group1/PPI30 clock adapter now calls the original CPU clock signal
handler through XNU's ordinary IRQ saved-state path. The security-enabled,
no-SD QEMU run using the physical-intended A32 handoff records stages100–102,
268 console callback bytes, returning clock IRQs, identical boot-text pixels
and no FIQ exceptions. The console journal helper and multiblob FEL loader have
synthetic positive/failure tests. A separate checker rejects a recovered run
that lacks actual console/guard records.

Physical runs019–021 verify all RAM input chunks, execute the display-to-kernel
handoff and recover to FEL with SRAM restored. Both stop at stage100, recorded
before the kernel branch. They do not establish physical XNU execution. Run020
shows the original handoff text on camera, late in the watchdog window; the one-frame
initializer in run021 leaves more kernel time but still ends at stage100.
14 CTests and 285 Python tests pass, plus repository audit.
No storage sectors are written. See [chapter72](72-pinephone-bounded-kernel-entry.md)
and [the evidence record](../validation/pinephone-bounded-kernel-entry.json).

A subsequent private entry trace (physical run022) records stages110 and111,
confirming execution through original table construction and the early cache
loop. It still has no console record; MMU completion is not established. The
same traced image reaches the console guard in QEMU. Watchdog recovery and
SRAM restoration pass. The final source suite passes 14 CTests and 286 Python
tests plus audit.

## Physical MMU and virtual kernel entry

Run023 records 162 clean events through virtual `arm_init` entry, with SCTLR.M
set. Watchdog/FEL recovery and SRAM restoration pass. The original C body,
diagnostic mapping cleanup and physical console remain unverified. The same
private stage reaches the bounded console with two returning clock IRQs in
QEMU. A standalone geometry-aware A53 cache helper cross-builds but is not
integrated. See [chapter73](73-pinephone-mmu-transition.md) and
[its evidence](../validation/pinephone-mmu-transition.json).

Later runs024–026 confirm low-mapping cleanup and original thread/CPU/platform
initialization. Runs027–028 lack the VM-return checkpoint, including the run
with the new cache-enabled A53 routine. The new routine passes QEMU ABI and
private kernel checks; its execution on the phone is not yet independently
observed. Camera output resumes and shows the diagnostic handoff text. Source
verification passes 15 CTests and 293 Python tests plus audit.


## Offline eMMC layout and read-only MMC2 protocol

An original GPT builder now composes root/data/FAT volumes and a checksummed
sunxi bootloader at 128 KiB, preserving root/data partition ordinals and
reserving the first MiB. An actual 1 GiB offline candidate passes per-region
hash readback and independent `sfdisk --verify`. The new 512 MiB data volume
passes HFS checks; the original root remains unchanged with newer-checker
folder-count migration findings recorded. A separate bounded, read-only
MMC2/eMMC command transport has fake-controller tests but no physical board
initialization or XNU integration. Source verification passes 16 CTests and
304 Python tests plus audit. No eMMC write or usable physical OS boot is
claimed. See [preparation and limitations](75-pinephone-emmc-preparation.md).

## Native display dim caller and button HID boundary

A separate QEMU/GDB trace captures the original 4A102 SpringBoard
`SBAwayController dimTimerFired` chain entering LayerKit's screen-blank
request. Two visible swaps complete after the request; the first null,
opaque-black swap follows 0.521 seconds after it. A process-aware capture
independently identifies SpringBoard PID 15 as the swap client. The
[caller checker](../scripts/check_native_screen_blank_caller.py) passes on
the retained private trace and rejects synthetic wrong-call, wrong-order and
wrong-command controls. The earlier frame-hash checker also still passes.

Original prelinked AppleM68Buttons code for N45 uses hold/menu and HID
Consumer page `0x0c`, usages `0x30`/`0x40`. The source-tracked button HID
adapter preserves failed edges for retry and rejects N45 volume keys. It
passes a synthetic host test and an ARM32 Thumb/soft-float/fixed-r9 object
cross-build. Full source checks pass 18 CTests and 309 Python tests, plus
repository audit and whitespace check. No live guest button event, wake
frame, physical XNU execution or physical eMMC cold boot was observed. See
[the input contract](../specs/guest/native-button-hid.json),
[input evidence](../validation/pinephone-native-button-hid.json) and
[display evidence](../validation/pinephone-native-display-blank.json).

## Physical first-print exception and isolation (historical interpretation)

**Correction, 25 September 2026:** The linear camera projection behind the
Thumb/HFS conclusion below was wrong. Curved-projection re-decoding shows an
ARM-state CP15 barrier instruction at `c00611d8`; restoring CP15BEN lets
original Darwin text appear physically. The following paragraph documents
what the earlier experiment concluded at the time and is superseded by the
current milestone above and [chapter 77](77-physical-first-verbose-milestone.md).

Later one-shot eMMC diagnostics reached the original XNU console setup on
the PinePhone with the A53 range-clean helper. The original console
callback delivered multiple characters; a separate synthetic 111-byte
call completed through the same physical panel renderer. Spatial vector
probes then identified the physical first-print stop as a Thumb undefined
instruction, with camera-derived `LR_und=0xc00e33fc` and
`SPSR=0x800003f3`. The inferred fault address `c00e33fa` lies in inline
kernel data. Three subsequent physical controls replaced the character
renderer with a no-op and progressively restored original XNU console
dispatch, log append and source pointer. All three retained the same
undefined-instruction class and LR candidates. The source of the invalid
branch remains unproven. QEMU normal and synthetic-fault controls passed
for each probe; the QEMU normal no-op runs later parked on the diagnostic
IRQ vector and are not evidence of a complete boot. After each phone run,
Jumpdrive returned and the original eMMC kernel/module hashes, `D`
selector and unmounted host partitions were verified. The source suite
passes 350 Python tests and 20 CTests, plus repository audit, whitespace
check and external QEMU source-pin verification. See [the detailed boot
frontier](73-pinephone-mmu-transition.md), [vector record](../validation/pinephone-emmc-firstprint-undefined.json)
and [isolation record](../validation/pinephone-emmc-firstprint-isolation.json).

## Physical user SWP frontier, 26 September 2026

The original physical XNU boot selected `disk0s1` and then entered user ARM
code. A bounded observer recorded a VFP instruction followed by repeated
undefined exceptions at a `SWP` opcode. The tracked compatibility core now
decodes user ARM SWP/SWPB, conditions and register aliases. A private
single-core copyio binding passed the measured swap: physical run 031
advanced from storage completion 472 to 6,299. A second physical run
disabled routine sector trace and logged successful swaps at two distinct
user-code PCs. Both runs reset to U-Boot without a panic line. No physical
HFS mount or launchd line was captured. The exchange backend's COW,
read-only, fault and cross-thread semantics remain unverified; the reset
cause is unknown. See [the SWP contract](79-pinephone-aarch32-swp.md) and
[compact evidence](../validation/pinephone-user-swp-2026-09-26.json).

A firmware-independent bundle assembler now checks input hashes, call bytes,
link placement and an empty timer slot before emitting isolated work copies.
Using the ignored run-031 inputs, it reproduced the exact SHA-256 hashes of
both physical-candidate images. Three synthetic tests cover restricted
changes, input immutability, wrong hashes and a wrong call site. This is a
host build and verification result; no new physical boot was attempted while
the phone's 1% battery is charging.

## Physical clock and storage reliability, 27 September 2026

The charged phone now supplies root-mount and launchd/launchctl evidence. A
disposable sector survives reboot with verified restoration. A clock-only
physical control changes the advertised timebase from 62.5 MHz to 24 MHz,
reducing the same nominal one-second delay from 3.01 to 1.01 seconds. The
source suite passes 24 CTests and 382 Python tests. Sync ordering, a yielding
private binding and rejection diagnostics are integrated. Physical run 043
mounts `/private/var` writable at 234.867 seconds and reaches original launchd
`BOOT_TIME` at 441.442 seconds. Its 600-second capture has no transport
failure, sync-failure message or panic, but records 138 rejected root writes.
A wider root/data candidate is built, not staged. Guest-file persistence and
clean reboot remain unestablished. See
[the detailed record](80-pinephone-clock-and-storage-reliability.md).

## Physical feedback into QEMU, 27 September 2026

External patch 47 makes the PinePhone counter exactly 24 MHz and models the
ignored MMC2 NTSR bit. Timer IRQ, missing-group, legacy-frequency, MMC2
read/write, corruption and reference SYSIC controls pass. The former binary
fails the new frequency and mode-bit controls. Source checks pass 24 CTests
and 383 Python tests; patch replay matches the locked tree.

Six private native experiments preserve the phone while testing its current
boot files in QEMU. Full-tree runs expose Samsung EdgeIC, clock and VIC
accesses. A headless tree with 34 legacy compatible matches disabled mounts
root read-only and data writable at about 17.6 seconds, runs original
userspace and later enters `ml_arm_sleep`. No literal `BOOT_TIME` marker or
kernel abort occurs in its 180-second capture. A new QEMU process reads
changed root and data sectors, but post-run host checks find new root bitmap
and header discrepancies alongside legacy folder-count findings. Clean
filesystem, file persistence, sleep/resume and graphical acceptance remain
open. See [chapter 81](81-pinephone-qemu-physical-feedback.md) and
[compact evidence](../validation/pinephone-qemu-physical-fidelity-2026-09-27.json).

## PinePhone idle power and HFS follow-up, 27 September 2026

The checked XNU diagnostic declines the automatic idle-sleep timer request,
preserves the original deep-sleep path with a one-time UART marker and emits
a 20-second heartbeat from the clock interrupt. A direct low-level return
panicked in QEMU; the guarded headless QEMU run reached `BOOT_TIME` and stayed
live for 140 seconds. On the phone, root and data mounted, `BOOT_TIME`
appeared at 260.418 seconds, and 45 heartbeats continued through a 900-second
observation without a deep-sleep marker or kernel panic. No screen/wake
acceptance was performed.

The phone rejected 138 root write attempts. They correspond to the
`disk0s1: unsupported function.` lines; the rejection also set the
provider's sticky write-failure flag, so four later sync calls returned
reason 1. Read-only `fsck_hfs` on the post-boot physical data copy reports
only the missing folder-count flag for catalog ID 33, but exits 8. A
disposable QEMU root with writes permitted acquired new bitmap/header
inconsistencies. A guest-created 65-byte data file kept its hash across a
second QEMU process, but explicit guest sync, clean restart and guest file
readback were not achieved; two second-boot trials did not reach `BOOT_TIME`
within 100 and 150 seconds. Root writes remain disabled on the phone. `make test` passed
24 CTests and 388 Python tests. See [chapter 82](82-pinephone-power-and-hfs-integrity.md)
and [the compact evidence](../validation/pinephone-power-storage-2026-09-27.json).

A later disposable QEMU control kept the same power bundle but allowed root
and data writes: its second boot reached `BOOT_TIME` in 150 seconds. The root
allocation bitmap and header free count agreed after that boot, unlike after
its first unclean stop, but `fsck_hfs -fn` still found new header fields to
repair. This narrows the repeat-boot difference to storage policy while
leaving clean-root and guest-sync acceptance open; see [chapter 82](82-pinephone-power-and-hfs-integrity.md).

A 600-second writable QEMU continuation retained the same root header
findings. A new **QEMU-only** power build redirects the automatic idle timer
to a one-time UART marker before returning; a fresh-card 150-second run
reached `BOOT_TIME`, printed `AppleHV: idle sleep request` once and kept eight
heartbeats, with an unchanged root volume hash. This new marker has not been
tested or staged on the phone. See [chapter 82](82-pinephone-power-and-hfs-integrity.md).

The ongoing physical UART archive subsequently captured 196 heartbeats over
about 65 minutes, followed by an unexplained reset into Jumpdrive at 08:15
UTC. Read-only recovery hashes show the root unchanged and data changed;
there is no readable panic in the transition. The USB gadget is not attached,
so USB recovery copying was unavailable. A later read-only, chunked UART
transfer supplied a hash-verified full data copy and fsck. No additional
phone boot or media write was performed. See [chapter 82](82-pinephone-power-and-hfs-integrity.md).

A separate QMP `system_powerdown` probe was acknowledged after QEMU
`BOOT_TIME`, but yielded no guest shutdown, sync marker or exit in 40 seconds.
The runner stopped that disposable machine; it is not clean-reboot evidence.

While Jumpdrive USB data remained detached, read-only UART reads showed the
current physical data volume's primary header and allocation bitmap agree at
127,969 free blocks. Its stale alternate header exactly matches the preboot
and prior recovered copies, so that difference is not new. This partial
metadata check preceded the full UART copy described below; see
[chapter 82](82-pinephone-power-and-hfs-integrity.md).

An isolated QEMU storage probe logged successful guest calls to the queue-drain
sync entry (14 on a prewrite card), while idle-request and heartbeat markers
continued. It did not provide a clean guest shutdown or `BOOT_TIME` in the
extended trial; read-only fsck after an unclean stop still found new root
bitmap/header discrepancies. This narrows the question to persistence and
HFS ordering rather than absence of sync calls, without validating durable
media flush or reboot/readback; see [chapter 82](82-pinephone-power-and-hfs-integrity.md).

Sector-level comparison explains 129 of 138 rejected physical root writes:
they address the 8 KiB nodes of a 1 MiB HFS attributes B-tree newly created
on a disposable writable QEMU root. The root originally has no attributes
fork. The guest caller and read-only mount transition remain unidentified;
root writes stay disabled on the phone. See [chapter 82](82-pinephone-power-and-hfs-integrity.md).

The latest physical data volume was reconstructed from 128 independently
CRC-checked UART chunks; its 512 MiB hash matches the phone's direct read.
Full read-only fsck reports only the same folder-count flag at catalog ID 33,
with no bitmap/header issue, but exits 8. A preferences-file hash persisted
across physical recovery copies, and a new 65-byte MobileCal plist is present
after the later boot. The reset was abrupt and physical sync status was
poisoned by rejected root writes, so clean sync/reboot acceptance remains
open. See [chapter 82](82-pinephone-power-and-hfs-integrity.md).

Disposable QEMU syscall probes advanced the storage check. A guest BSD
`sync` returned zero, and a 47-byte marker in the data volume survived a
host-stopped process and was read byte-for-byte by a guest on a second boot.
Post-run full data checks reported only the existing folder-count flags at
IDs 32 and 33, with no bitmap or volume-header issue. A direct guest
`reboot(0)` entered shutdown but did not complete a platform reset: one run
stalled after `MACH Reboot`, and another aborted with a fault at `0x20`.
The input root already carried its header findings, and no root-integrity
acceptance or clean reboot is claimed. Physical root writes remain disabled;
see [chapter 82](82-pinephone-power-and-hfs-integrity.md) and the
[compact evidence](../validation/pinephone-power-storage-2026-09-27.json).

The same HFS shutdown abort was reproduced from a source-root copy without
pre-existing bitmap or volume-header findings. Its faulting instruction is
in `_hfs_swap_BTNode`, reached through buffered write, fsync and unmount;
the specific volume remains unknown. A separate clean-root QEMU boot
reached `BOOT_TIME`, wrote and synced a persistent data marker, then printed
`MACH Reboot`. QMP requested a host-mediated reset after that marker, and
a second `BOOT_TIME` boot read the marker byte-for-byte. Data fsck still
reported only legacy folder-count flags. Root fsck acquired new header
count/`nextCatalogID` findings after the first process, so neither clean
root integrity nor a guest-completed reset is accepted. See
[chapter 82](82-pinephone-power-and-hfs-integrity.md).

## Native physical buttons (2026-09-29)

The original 4A102 AppleM68Buttons HID client now receives native PinePhone
input. In QEMU, two synthetic short Power taps through the 40 ms poller
alternated a captured black scanout and the Connect-to-iTunes graphic. On
the physical phone, three brief Power taps woke, blanked and woke the panel;
the user confirmed the visual sequence, and UART captured the matching HID
hold press/release events. In a second boot, Volume Up and Down each sent
one Home/menu press/release pair. Both boots ended with a guest-requested
clean reboot to Jumpdrive. Each post-run full data-volume copy had its clean
bit set and passed read-only fsck with exit 0; the root hash was unchanged.
Battery readings were 28%, 27%, then 26% while charging. The selector was
verified back at recovery `D`, and staged and rollback file hashes matched.
See [chapter 84](84-pinephone-native-buttons.md) and the
[compact evidence](../validation/pinephone-native-buttons-2026-09-29.json).

## Native brightness, synced photos and screenshots (2026-09-30)

Physical trial 16 showed the synced offline grid in Photos, changed panel
brightness through Settings and saved four original 320×480 TIFF screenshots
with the Volume Down shortcut. The user reported that pinch did not zoom and
that the lower slider range became fully dark. After a clean UART reboot,
the full 512 MiB data copy matched its UART hash, passed fsck and confirmed
an unchanged root. Screenshots converted losslessly to PNG on the host.
Photos excludes the Camera Roll on the N45 camera-less profile; screenshots
remain available through automatic extraction. See chapters 87–89.

The brightness revision maps the slider to the device-tree visible minimum
while retaining complete blanking. QEMU verified original brightness writes
and a clean reboot. The touch revision assigns distinct stable finger
identities, fixing a collision in the original HID child-event table.
All 30 CTests and 447 Python tests pass. The combined build passed a QEMU
boot and clean reboot, but its headless tree disables Z2; a separate SPI2
tree repeats an early null abort. Physical trial 18 received explicit user confirmation of the visible minimum,
Power blank/wake and pinch enlargement. It completed a clean UART reboot;
the full data copy matched its UART hash, retained the clean bit, passed
fsck and confirmed an unchanged root. Automatic extraction recovered six
valid screenshots, including two from that trial. No PMIC configuration,
CPU clock or root-volume change was made.

## Original transaction checks, 1 October 2026

The generic helper and strict iPod Boolean guard pass 36 CTests and 460 Python
tests. After checkpoint commit `2752057`, the static original AArch64 Linux fixture
ran on the physical PinePhone and exited 0 with its pass marker. Its intentional
assertion-failure control exited 1 without a pass marker. All seven protected
hashes match before/after and RAM probe files are removed. Neither native XNU
VM callbacks nor the activated UI are tested here. [Method and limits](93-synthetic-transaction-validation.md).

## 1 October 2026: M68 physical home-screen follow-up

The exact owner candidate reached the home screen without the waiting alert;
Settings and Photos touch were confirmed by the user. UART records clean BSD/
Mach reboot and Jumpdrive recovery without panic. Full recovery copies show
unchanged M68 root, clean data with fsck exit 0, preserved N45/GPT hashes and
39 matching boot files. No screenshots were recovered; camera capture is
unaccepted. [Compact evidence](../validation/pinephone-m68ap-physical-2026-10-01.json).

## 1 October 2026: rear-camera identity Gate 0

The native poller reads OV5640 registers `0x300a/0x300b` as `0x56/0x40`
over GPIO PE12/PE13, seven-bit address `0x3c`. UART reports error 0, restored 1,
restore error 0 and identical PMIC snapshots. The run records no panic or
storage failure and returns through clean BSD/Mach reboot to Jumpdrive.
Full M68 root and N45 root/data/GPT hashes remain unchanged. M68 data passes
read-only fsck exit 0 with the clean bit; it is then restored byte-identically
to the pre-trial snapshot, with 32 write/readback checks and a full final hash.
The accepted home-screen boot profile is restored; 52 boot files match their
manifests. The phone remains in recovery with selector D and a read-only gadget.

The exact-build Ghidra report maps the stock preview to six 400×304 BGRA
CoreSurfaces, the separate sensor/frame user clients, notification-port
completion and LKImageQueue display/release path. Still capture requests
1600×1200 before JPEG compression. This is static mapping: CSI capture,
Camera app preview and the bridge are not implemented. The full source suite
passes 37 CTests and 462 Python tests. [Probe](94-pinephone-camera-gate0.md),
[interface map](95-m68ap-camera-interface-map.md),
[compact evidence](../validation/pinephone-camera-gate0-2026-10-01.json).


## 1 October 2026: one rear-camera VGA frame in reserved DRAM

AHV-028 captures one 640×480 UYVY frame at stride 1280 through A64 CSI,
using mainline Linux v6.12 OV5640 tables/PLL settings, the reviewed 24 MHz
MCLK and libmegapixels board wiring. The source-derived global sunxi MBUS
translation maps CPU PA `59001000` to bus `19001000`, FIFO word `06400400`.
Four earlier attempts using the unadjusted word address left the intended
buffer poisoned and were rejected; their storage hashes also remained
unchanged. Startup FD rejection and explicit A53 DMA ownership maintenance
remain covered by host tests.

The accepted UART reports ID `5640`, error 0, frame CRC32 `12e2553c`,
307,200 luma samples, min 2/max 6/mean 3.982, histogram
`307200 0 0 0 0 0 0 0`, no poisoned rows and intact guards. This is a very
dark nonconstant first frame; useful exposure, color and scene content are
not established. The buffer is separate from the allocator, scanout and
graphics pool. No frame is displayed, converted to BGRA or sent to an app.

Sensor standby, CSI idle/configuration, owned clocks/pads and Gate 0 power/
reset/MCLK all restore; PMIC snapshots match. No panic or write opt-in is
logged. Clean BSD/Mach reboot returns to Jumpdrive in a 48.71-second run.
Full N45/M68 root/data, both GPT, SD boot and AHVBOOT hashes match before and
after the entirely read-only guest interval. Both HFS data clean words remain
`80000100`. No data restoration was used and no fresh post-run fsck was run;
byte identity preserves the prior fsck-clean baseline. The original HOME
profile is then restored through verified FAT renames outside that interval,
with all 14 HOME files, 14 capture files and N45 boot files verified, followed
by another full seven-region comparison. Both gadget LUNs are read-only,
host mounts are removed, and the phone remains in recovery with SD default D.

The exact final source passes 38 CTests and 463 Python tests; repository audit
passes. QEMU gates the same profile's bounded failure, boot, clean reboot and
read-only full-disk hash; it does not model OV5640/CSI DMA and provides no
physical-frame evidence. [Programming and sources](96-pinephone-camera-capture.md),
[compact evidence](../validation/pinephone-camera-capture-2026-10-01.json),
[next queue interface](95-m68ap-camera-interface-map.md).


## 1 October 2026: stock M68 screenshot preference and saved TIFF

AHV-029 identifies `SBMobileScreenshotr` in domain `com.apple.springboard`
from the original SpringBoard preference reader in Ghidra. It was absent
on M68 and true on the working N45 data copy. An isolated rollback-backed
M68 copy enables that boolean in the original binary plist, preserves other
settings and creates missing root/mobile Camera Roll directories as 501:501.
No button or boot-profile code changes. The prepared copy passes QEMU boot,
clean reboot, preference readback and data fsck.

One phone boot records the original screenshot chord and saves
`mobile/Media/DCIM/999APPLE/IMG_0001.TIF` with its thumbnail. The 320×480
image shows the charging lock screen; automatic PNG extraction matches every
RGB pixel. The user reports a temporary pause and a second press around
reboot. One complete chord and one TIFF are observed. The host requested
clean reboot 20.09 seconds after the recorded chord; BSD/Mach reboot and
Jumpdrive recovery pass without panic. Capture latency and the pause cause
are unmeasured.

The full 512 MiB post-run copy matches the phone hash, retains HFS attributes
`0x80000100` and passes read-only fsck exit 0. N45 root/data, M68 root, both
physical and both logical GPT regions, AHVBOOT and SD boot are unchanged.
All 14 M68 HOME files and 13 N45 boot files match, and selector `D` is retained.
The phone remains in recovery with both gadget LUNs read-only and both host
disks unmounted. The fix and TIFF remain on M68 data; the complete pre-fix
rollback is kept. Host checks pass 38 CTests, 465 Python tests and audit.
Gallery visibility and the Camera app bridge are not accepted by this run.
[Exact preference and procedure](97-m68ap-screenshot-preference.md),
[compact evidence](../validation/pinephone-m68ap-screenshot-2026-10-01.json).


## 1 October 2026: stock Camera completion throughput, display still black

The stock M68 app now submits real 304 × 400 BGRA surfaces and receives
continuous completions from the single-core OV5640 backend. The fourth phone
trial delivered 279 frames without bridge errors; a measured 269-interval
window gives 21.518 deliveries/s. The owner still saw a black view, so visible
preview and display fps remain unproven. Capture duration is controlled by
owner feedback, client close or inactivity. Sensor/CSI/power restoration,
clean reboot, all eight storage hashes and both data clean bits passed.

The exact local CPU renderer skips the queued CoreSurface object type. A new
original adapter registers the same retained, locked pixels as shared bitmap
images for the existing display queue; its physical acceptance is pending.
Host checks pass 43 CTests, 466 Python tests and repository audit.
[App bridge and evidence](100-pinephone-camera-app-bridge.md).


## 1 October 2026: owner confirms live stock Camera preview

The sixth app trial installed the shared-bitmap callback, and the owner
confirmed that Camera shows a moving image. Rendering is visibly slow; about
23 native completions/s must not be presented as displayed fps. The displayed
15 fps target, orientation/exposure acceptance and still photography remain
open. Shutter input enters the unsupported still mode and closes the iris
without saving. Capture restoration, clean reboot, all eight storage hashes and both data
clean bits passed without restoration.
[Implementation and limitations](100-pinephone-camera-app-bridge.md).


## 1 October 2026: smoother, upright stock Camera preview accepted

The seventh app trial validates the guarded cacheable CSI ring on the phone.
The owner reports a substantial improvement and accepts orientation and room
exposure. Native completion reaches 29.507/s and panel updates 30.263/s;
release metadata distinguishes only 7.904 distinct renderer-selected images/s.
The 15 fps image target remains open. The owner prioritizes still capture and
durable saving next. Current capture, iris recovery and saving remain separate
work; the shutter mode is still unsupported. Sensor/CSI/power restoration and
DMA guards pass, followed by clean reboot, all eight matching storage hashes
and both clean data bits. Host checks pass 44 CTests, 466 Python tests and
audit. [Measured preview and limits](100-pinephone-camera-app-bridge.md).


## 1 October 2026: VGA still-saving candidate

Original still/thumbnail conversion and capture-bridge ownership tests pass
45 CTests, 466 Python tests and ASan/UBSan. The native module fits its existing
32 KiB reservation. The candidate retains the stock software JPEG and album
path and enables only the existing bounded M68 data write policy. Two exact
QEMU repeats each cleanly reboot with 29 changed sectors, all inside M68 data,
fsck exit 0, clean data and unchanged source backing. An earlier emulator run
exited before the requested reboot without a panic marker; that failed gate
is retained and its cause remains unclassified. Physical saving, gallery
visibility and fresh-boot persistence are pending.
[Still contract and acceptance](101-pinephone-camera-still-saving.md),
[compact evidence](../validation/pinephone-camera-still-saving-2026-10-01.json).

## 1 October 2026: first still completes; hardware JPEG client blocks saving

The phone completes a genuine 640×480 still with error zero, then opens the
obsolete Samsung JPEG client. The owner sees a closed shutter; no thumbnail
transfer, resumed preview or saved JPEG follows. Native capture restoration
passes, but recovery occurs without a Mach reboot marker. The complete data
copy matches the phone and passes read-only fsck, while its clean bit is unset.
All nine regions outside M68 data remain unchanged. Three checked data chunks
restore the full retained clean baseline, with every protected hash verified.
The revised exact-build candidate returns unsupported only from the Samsung
JPEG class's client-open method, allowing the existing stock software encoder.
Physical saving and persistence remain pending. The current host suite passes
45 CTests, 466 Python tests and audit.
[Still trial and recovery](101-pinephone-camera-still-saving.md).

## 1 October 2026: software JPEG selection and metadata preparation

The second phone still completes with error zero and rejects the unsupported
hardware JPEG client, but the owner reports Camera exiting after the shutter
operation. There is no saved JPEG, thumbnail transfer or available app crash
report. Native restoration and requested Mach reboot pass. The complete data
copy is clean, fsck returns zero and all nine protected hashes match; that
image is retained as the next rollback baseline.

Private stock-code inspection shows that software JPEG reads width and height
before its first CoreSurface lock. An isolated ARM CPU test with zero unlocked
dimensions reaches the stock fatal empty-image error. Running the compiled
photo-event lock/unlock helper first produces a valid 640×480 JPEG from an
original synthetic YUYV gradient; missing-surface and failed-lock controls pass.
The experiment stubs host services and does not establish the phone's exact
exit cause. The revised candidate passes QEMU boot and clean reboot in 104.83
seconds, changes only 29 sectors inside M68 data, and preserves its source
disk. Current host checks pass 45 CTests, 466 Python tests and audit. Physical
JPEG/gallery/persistence acceptance remains pending.
[Metadata experiment and limits](101-pinephone-camera-still-saving.md).

## 1 October 2026: direct JPEG-entry metadata preparation

The third phone trial proves the photo-event preparation did not run because
PhotoLibrary consumes event 16 and forwards only preview event 8 to the image
queue helper. The still completes, software JPEG is selected and Camera exits
again before a thumbnail or saved JPEG. A complete readback is clean, fsck 0
and all nine protected hashes match.

The next exact candidate redirects JPEG entry itself. It locks and validates
the supplied 640×480 YUYV surface, unlocks it, executes the two displaced
prologue instructions and resumes the unchanged stock encoder. Missing and
failed-lock controls clear the output and return failure without allocation.
The actual generated helper plus stock ARM encoder produces a valid
27,991-byte JPEG in the isolated CPU test. The generic transaction limit is
twelve guarded words; new fault injection covers a ten-word transaction over
three pages. The exact candidate passes QEMU clean reboot in 101.3 seconds,
with 29 changed sectors confined to M68 data, clean fsck and unchanged source.
The host suite passes 45 CTests and 466 Python tests; audit passes. Physical
JPEG, gallery and fresh-boot persistence remain pending.
[Direct-entry contract and limits](101-pinephone-camera-still-saving.md).

## 1 October 2026: persistent stock Camera JPEG saving accepted

The direct JPEG-entry metadata preparation completes two physical stills,
stock software JPEG encodes and synchronous thumbnail transfers with error
zero; preview resumes. The complete clean 512 MiB readback contains two valid
640×480 JPEGs, portrait EXIF orientation 6 and valid stock thumbnails. Both
JPEGs decode to the upright scene, including the first photo whose initial
on-phone view was black. That transient display cause remains unclassified.

The owner confirms that both saved photos reopen after a fresh boot of the
unchanged candidate. No new still executes, and both JPEG hashes remain
byte-identical. Both trials wait for owner feedback before clean shutdown,
reach Mach reboot without a panic, and pass full matching data copies,
read-only fsck 0, clean-bit and all nine protected-region checks. The photos
and both clean images are retained. AHV-031 is complete; AHV-032 now diagnoses
the gap between roughly 30 native deliveries/s and 8 distinct renderer images/s.
45 CTests, 466 Python tests, focused sanitizers and repository audit pass.
[Saving and persistence evidence](101-pinephone-camera-still-saving.md),
[compact record](../validation/pinephone-camera-still-saving-2026-10-01.json).

## 1 October 2026: Camera queue admission and renderer retirement

The retained physical baseline delivers 29.507 native frames/s but selects
7.904 distinct images/s. Its stock queue accepts 417 images and drops 1,138,
or 73.18% of submissions; 414 selected images receive 1,591 render uses.
Exact stock inspection identifies capacity two and three framebuffer pages.
Images remain protected until their completed update reaches their last
render use; repeated rendering refreshes that last use.

Twelve isolated CPU replays execute unchanged ARM queue admission, selection,
release and display-page completion bookkeeping. With three pages, capacity
two produces 7.58–9.92 distinct images/s across the tested timestamp ages.
Capacity six admits all 400 frames and selects about 29.5/s in every tested
age without relaxing completion checks. The one-page and capacity-four
controls support queue occupancy as a bottleneck. Source identity and no
invalid memory access pass. Pixel rendering, scheduling and scanout are not
modeled; actual phone completion timing and timestamp age remain unmeasured.
No physical performance change executes. The next comparison is capacity
two versus six with per-frame completion and drop-reason instrumentation,
preserving single-core execution, saved photos and storage integrity.
[Diagnosis and limits](102-pinephone-camera-render-rate.md),
[compact evidence](../validation/pinephone-camera-render-rate-2026-10-01.json).

## 1 October 2026: matched Camera queue comparison

The matched physical two/six-entry profiles select 7.893 and 16.520 distinct
images/s in their pre-still steady intervals. Full-queue drops fall from
approximately 73% of submissions to zero; one capture surface remains
available and completed-update checks stay intact. The longer candidate
interval averages 16.496/s, but its last interactive window falls to 12.662/s.
About 37% of admitted images are released without rendering; the remaining
loss is downstream of admission. Panel updates do not prove distinct scanout.

The owner accepts smoother preview, gallery opening and resumed preview.
Additional genuine VGA JPEGs save, all preexisting photos remain identical,
and both full 512 MiB data copies pass clean-bit, fsck 0 and all nine protected
region checks. Saved-photo quality and moving-line classification remain
unfinished. The unchanged final sources pass 45 CTests, 466 Python tests and
the repository audit in the retained approved test run.
[Measurements and limits](102-pinephone-camera-render-rate.md),
[compact evidence](../validation/pinephone-camera-render-rate-2026-10-01.json).

## 1 October 2026: final Camera charging trial and owner wrap-up

The exact native profile's USB field transaction applies 900 mA on the
owner-reviewed laptop connection. Eleven steady Camera samples measure
87–109 mA net battery charging, median 101 mA. The same trial selects
17.785 distinct images/s before its first still, with zero full-queue drops;
other admission-to-renderer loss remains. Display-copy logging changes from
four to 64 frames after an exact native-source reproduction. Estimated UART
wire occupancy falls from about 17.08% to 8.43%; this is not a CPU-cost proof.
CPU clock and CPU rail configuration remain unchanged.

The owner tests preview, saved photo and resumed preview and reports stable
behavior. USB restoration verifies 500 mA before clean Mach reboot; recovery
independently reads 500 mA and charging. The complete 512 MiB readback matches,
fsck exits 0 with the clean bit set, and all nine protected regions match.
Seven valid JPEGs are retained; every preceding photo stays byte-identical.
All 46 C tests, 466 Python tests, actual compiled ARM callback tests, exact
QEMU clean reboot and the repository audit pass. Native charging is physical
evidence; QEMU has no analog charging model. Long-term thermal behavior is
unmeasured. The port is released, and higher-resolution photos plus remaining
throughput/startup work are deferred to the next session at the owner's request.
[Charging measurements](86-pinephone-native-battery-and-power.md),
[Camera limits](102-pinephone-camera-render-rate.md),
[compact charging evidence](../validation/pinephone-usb-input-trial-2026-10-01.json).


## 2 October 2026: complete original iPhone 3.1.3 inspection and selector core

The official iPhone1,1 / 7E18 archive is preserved and all components privately
extracted: full root and both ramdisk trees, all 18 IMG3 DATA payloads, two
plaintext WTF payloads, ten decoded boot graphics and the complete ARMv6 dyld
cache. Independent full-block CBC and LZSS recover the exact declared kernel
size and Adler-32; a separate root decode reproduces the DMG byte-for-byte.
The import utility's root failure and partial-block tail errors are retained.
All three 3.1.3 filesystems pass read-only fsck and remain unchanged. The
preserved 1.1.4 archive reports older folder-count metadata findings without
repair. Full catalogs contain 3,281 and 12,141 files, with 1,034 changed shared
paths, 9,828 additions and 968 removals.

The original C framebuffer selector chooses the newest ready version after a
visible twelve-second countdown, pauses on navigation and retains recovery.
Final checks pass 47 CTests, 477 Python tests, focused ASan/UBSan and actual
desktop/mobile browser timing. Freestanding A64 linking succeeds; no physical
menu backend or 3.1.3 guest executes. XNU 1357 needs new bindings and isolated
root/data preparation. No phone connection, staging or flashing occurs.
[Inspection, exact limits and next gates](103-iphone-3.1.3-and-boot-selector.md),
[compact evidence](../validation/iphone-3.1.3-inspection-2026-10-02.json).

## 2 October 2026: 3.1.3 kernel entry, reused adapters and root-device wait

The exact-build entry diagnostic now covers 4A102 and 7E18. Both original
kernels reach entry, ARM initialization and VM initialization in partial
PinePhone QEMU, then encounter the expected unsupported ARM1176 PPMR read.
The 7E18 contract uses boot-argument version 6 and a 0x9000-byte initial
table region. It is statically derived; no live 7E18 iBoot handoff is captured.
The legacy staged kernel, relocated arguments, handoff image and trace hashes
reproduce the preceding baseline exactly. All original inputs stay unchanged.

A private staged 7E18 diagnostic uses a new original mapped A64 UART backend
and the existing timer/GIC and read-only RTC sources with inspected bindings.
The final 15.023-second run initializes the calendar and waits for `disk0s1`.
Its last sample records 1,711 interrupts and 1,711 completed XNU clock callbacks;
the entire bounded trace has zero Undefined Instruction and zero Data Abort
exceptions. Earlier interrupt-parent/tree failures and the pre-calendar wait
remain separately preserved. The final diagnostic tree is still incomplete.

The new storage ABI inspection verifies 27 storage targets and six common
object/meta slots. The old regression still verifies 24 storage targets.
Common slots have moved and three methods were added, so the current native
storage nub cannot be reused unchanged. No disk, root mount, userspace, GUI
or physical 3.1.3 execution is established. Jumpdrive's UART shell responds
to `uname -a`; no profile, volume, PMIC setting or saved photo is changed.

The final sources pass 48 CTests, 483 Python tests and focused UART
AddressSanitizer/UBSan checks. Full test logs and the repository audit result
are retained in the evidence. No emulator source change is required.
[Execution details and next storage acceptance](104-iphone-3.1.3-qemu-entry.md),
[compact evidence](../validation/iphone-3.1.3-qemu-2026-10-02.json).

## 2 October 2026: 3.1.3 read-only root and launchd exec

The shared storage and software-AES adapters now select bounded layouts and
bindings by exact kernel hash. In partial PinePhone QEMU, 7E18 mounts its own
read-only `disk0s1`, starts stock AppleMobileFileIntegrity, and returns from
SVC to launchd's dyld entry at 2.516 seconds. Six primitive AES vectors and
seven service cases pass. The bounded run stops at 2.888 seconds without an
Undefined Instruction or fatal panic; its nine Data Aborts include demand paging.
The isolated logical disk hash is unchanged.

Removing unsupported Samsung controller/UART advertisements lets the stock
`IOResources` matching pass finish, with AMFI initialization observed.
Stock resource ordering supports the diagnosis of the earlier intermittent
partition-publication wait; its exact stalled notification order was not captured.
No security implementation or policy is changed. Captured MMU registers and
page tables establish Strongly-ordered, non-cacheable MMC2 and CCU mappings.

The final 4A102 regression passes both AES tests, original userspace/client
startup and clean reboot with the same shared adapter sources. Its disk hash
and source stat are unchanged; writes remain in RAM. Final host checks pass
48 CTests, 492 Python tests, focused ASan/UBSan and the repository audit.

Stage 1 is complete. The next stage begins with the required SWP scan of the
3.1.3 shared cache and root filesystem. No 3.1.3 SpringBoard startup, independent
data volume, physical staging or menu entry is established. The PPMR omission
remains diagnostic-only and must be replaced before hardware execution.
[Implementation and limits](105-iphone313-native-storage.md),
[stage evidence](../validation/pinephone-iphone313-storage-2026-10-02.json).

## 2 October 2026: 3.1.3 headless SpringBoard startup

The isolated guest proceeds through dyld, its 96,100,617-byte shared cache,
launchd, launchctl and filesystem checks into original SpringBoard main,
UIKit and QuartzCore. Ten crash reports identify the preserved HID-startup
assertion, “No window server display found”. This establishes the headless
startup milestone and the display work still required on the phone; it
does not establish a sustained session or rendered home screen.

The required initial immutable scan identifies four ARM SWP sites. The
unchanged decoder passes 1,425,187 sanitizer cases and a conservative check
of all 87 instruction-section candidates. Observed undefined exceptions
are handled VFP operations or retain explicit low-address attribution
uncertainty. New shared SWP and A53 helpers pass original CPU probes; the
SWP probe explicitly supplements QEMU's missing trap/attribute behavior
only in its synthetic fixture. Hardware trapping and cache behavior remain
unproven until physical execution.

A shared hash-selected partition shim keeps root read-only and admits the
new independent data volume to the RAM overlay. Original images stay
unchanged. Both layout variants pass 64 KiB queue rejection/retry tests;
an earlier 7E18 runtime also retains completed 64 KiB reads. The 1.1.4
regression reaches its UI client and BSD reboot/overlay-drain markers.
Extending that check exposes an unset EL2 vector base in the legacy QEMU
initializer; the cold-entry integration must fix it before hardware.

Offline snapshots are stopped while mounted and fail host fsck with
bitmap/header inconsistencies; their cause is not conclusively established.
No clean-volume or persistence acceptance is claimed. Physical staging,
display, touch, battery and the selector entry remain pending.
Stage 2 passes its headless acceptance; the full suite passes 48 CTests and
518 Python tests with unchanged sources. The pre-hardware A53 integration
and protected-storage checks remain mandatory before any physical run.
[Implementation and current checks](106-iphone313-headless-userspace.md),
[stage evidence](../validation/pinephone-iphone313-userspace-2026-10-02.json).

## 3 October 2026: physical 3.1.3 userspace and QEMU display consumer

Stage 3 subsequently passes on the physical PinePhone: original launchd,
complete startup root/data checks, read-only root/RAM-only data, Jumpdrive
recovery and all 14 protected-region hashes. That capture does not establish
physical SpringBoard or a screen. [Physical scope and receipts](107-iphone313-physical-userspace.md).

Stage 4's QEMU display consumer now publishes through the shared exact-build
adapter and renders the original setup/emergency screen. Default composition
exposes repeated MBX2D null-context crashes. Selecting QuartzCore's existing
software renderer through ordinary launchd environment configuration in a
private root copy keeps the same SpringBoard PID live at 75 and 120 seconds.
Framebuffer RAM captures show the readable screen and animated slider.
A separately guarded combined candidate delivers synthetic Home down/up
through original HID, wakes the display from idle blank and preserves its
read-only disk hash. Timer and sealed recovery bytes remain unchanged.

Shared checks pass 48 CTests, 532 Python tests and repository audit. Original
root/disk copies are preserved; no new physical staging occurs. Physical
display, touch, unlock and a home screen remain open. The configured root
requires its own reviewed physical baseline and rollback.
[Implementation, captures and limits](108-iphone313-display-compositor.md),
[pinned QEMU evidence](../validation/iphone313-display-qemu-2026-10-03.json).

The 5 October 7E18 USB trial passed two physical unpublished controller
construct/dispose cycles (constructors/deletions 2/2, class counts 0/0, no
owned resources). The raw sensor open failed `-4` and cleaned up; no identity
or samples were obtained. Its early completion reboot stalled before MACH
Reboot, so the owner reset into Jumpdrive. Full read-only 1 GiB recovery was
byte-identical to the accepted halt snapshot, with root/data fsck 0 and clean
bits, protected intervals intact and automount resumed. This establishes
lifecycle and storage recovery; USB enumeration/pairing remain pending. See
[Chapter 112](112-iphone313-usb-device-mode.md).

## 5 October 2026: restart localization, raw MPU sample and selector damage

Two later physical traces separate competing BSD shutdown callers from the
remaining native reset hang. The first records worker and init rebooting
concurrently; the next requests launchd shutdown and records only one caller,
stock sync/unmount returning and zero busy buffers. It still stalls after
host reboot. Both runs required owner reset and are not accepted restarts.
The prepared lower native drain/HVC trace is guarded and cross-built but has
not been staged. The normal profile retains disabled timed watchdogs.

The corrected original TWI1 lease preserves A64's disabled mux 7, rejects IRQ
mux 6 and restores unrelated fields. The phone's MPU6050 then answers `0x68`
and produces one real raw sample. The following result is retryable
data-not-ready; successful cleanup releases the lease. Added diagnostic
telemetry does not perform extra reads or change the public sensor ABI.
Six-face orientation and stock rotation remain pending.

The selector replacement uses a separate back buffer, bounded damage copies
and no redraw on unchanged ticks. Its actual C fixture checks framebuffer
equivalence, padding and rejection before partial writes. The pinned NuttX
build and selector FIT pass extent/hash checks. Installation and physical
visual/input acceptance remain pending.

Full recovery after the latest run is byte-identical across the entire 7E18
1 GiB window; root/data are clean and both fsck checks return zero. M68, N45,
GPT and other protected intervals match, with only intentional AHVBOOT
diagnostic staging changed. Saved photos are preserved. UART closed with a
remote acknowledgement; automount was resumed and its running process
identities verified. The phone is left in Jumpdrive while the owner is away.

Checks pass 60 CTests and 604 Python tests. The frozen 1.1.4 QEMU scoped
boot/reboot regression reaches `MACH Reboot` at 92.79 seconds with zero fatal
panics and an unchanged disk. Its broader camera report is not passing and is
not used as camera acceptance. See
[restart and recovery evidence](../validation/pinephone-restart-localization-2026-10-05.json),
[selector software evidence](../validation/pinephone-selector-damage-build-2026-10-05.json)
and [Chapter 113](113-pinephone-restart-and-boot-space.md).

The following offline USB step adds an original bounded OTG/PHY0 CCU lease.
Actual C fault fixtures cover conflicts, ambiguous writes, every modeled
acquire/restore read failure, failed readback and explicit cleanup retry with
prerequisites retained. Unrelated MMC/PHY1 fields and IRQ tokens are preserved.
The exact-build unpublished ARM object is 14,884 bytes with no undefined
symbols. Full checks pass 61 CTests and 604 Python tests. Native Device-map,
IRQ and exclusive-owner callbacks remain unbound; no hardware clock change,
new boot or USB enumeration occurred. See
[the software-only evidence](../validation/pinephone-usb-clock-lease-2026-10-05.json).


## 5 October 2026: final-stage restart watchdog recovery

The owner-authorized post-drain WDOG0 net now recovers the physical phone
automatically. The corrected trace proves stock sync/unmount, zero busy buffers
and native drain zero before arming; BL31 returns about 2.5 seconds later and
the explicit recovery trial returns to Jumpdrive. Both volumes are clean,
fsck returns zero and protected regions match. The first mapping-state fault,
its retained dirty readback and exact five-sector private-data fsck restoration
are recorded separately; all seven image hashes are unchanged. No runtime
watchdog or CPU clock change is introduced. EL2 localization, permanent normal
profile staging and ordinary selector restart acceptance remain pending.
The corrected checkpoint passes 62 CTests, 611 Python tests, audit and the
original A53 actual-HVC sink probe. See [the compact receipt](../validation/pinephone-final-reset-watchdog-2026-10-05.json)
and [Chapter 113](113-pinephone-restart-and-boot-space.md).

## 7 October 2026: guarded sustained MPU6050 sampling

One finite eMMC trial admits all five sensor-slot pages through the actual
7E18 page tables before bus access, then reads 100 consecutive MPU6050
samples with strictly increasing timestamps and no read errors. Mean gravity
is `(0.041482, 0.006206, 1.026641) g`. The observed callback rate is 6.798 Hz;
it does not measure the sensor's hardware output rate. The diagnostic restores
its retained MPU/TWI state at the 100-attempt limit.

The early watchdog and finite timer-pet lease return the phone to Jumpdrive
automatically in 154.018 seconds. Readback matches all 11 immutable intervals,
including the full M68/7E18 windows, and all 575 staged boot files. FAT and
7E18 root/data checks return zero; automount resumes and UART ownership is
released. The daily profiles and CPU clock are unchanged. There are no
GPT, bootloader, SD, PMIC or Apple userland text changes.

This passes finite raw sampling and its physical mapping/restoration gate.
Parent explicit CLEANUP/CLEAN_STATUS did not execute; stock motion publication,
PM/client lifetime, signed-axis calibration and rotation remain open. The
combined source suite passes 65 CTests and 757 Python tests, with zero skips,
plus repository audit. The separate fresh 1.1.4 QEMU regression still fails
its strict BOOT_TIME marker and remains recorded as a failure.
See [the physical receipt](../validation/pinephone-sensor-physical-stream-2026-10-07.json),
[capture analysis](drafts/7e18-sensor-stream2-physical.md) and
[owner calibration steps](OWNER-TODO.md).

The separate `iphone313-emmc-sensor-shutdown1` sibling subsequently reads
another 100 samples and requests stock launchd shutdown after the finite limit.
The pinned parent CLEANUP/CLEAN_STATUS calls precede the observed success
continuation; failures would panic/return before it. This passes that route
through source-backed execution inference, with no direct success log.
Stock sync and unmount return. Busy buffers and native drain status are zero,
and the post-drain watchdog net precedes the qualified EL2 reset. Automatic eMMC
Jumpdrive recovery takes 78.210 seconds. All 11 immutable hashes and 593
staged boot files match; FAT/7E18 HFS checks pass, UART closes and automount
resumes. Frozen daily profiles and the original 7E18 rollback remain identical.

This does not establish callback join/unload, stock PM/client lifetime,
calibration or rotation. Touch-client open and MACH Reboot were not recorded
in this finite shutdown run. The combined source suite is unchanged and its
17 focused profile methods pass. See
[the shutdown receipt](../validation/pinephone-sensor-shutdown-2026-10-07.json)
and [the closed capture analysis](drafts/7e18-sensor-shutdown-physical.md).
