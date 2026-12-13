# 61. Native audio provider: buffer core and integration boundary

The preceding [media diagnostic](59-native-display-service.md) established
that CoreAudio enumerates zero devices and MeCCA dereferences a null active
device. This chapter records the first original audio-buffer component and
the service integration. A private IOAudio2 publication experiment now clears
the captured null-device startup fault; sound output remains unimplemented.

## Implemented frame transfer

`platform/native/pinephone-xnu-audio/ring.c` drains interleaved frames from
a caller-owned circular buffer into a synchronous backend. It splits at the
wrap boundary, accepts partial backend progress, and clears only accepted
frames. A backend that cannot accept samples returns zero. Pending samples
and the cursor remain intact until acceptance; previously completed spans
remain committed if a later span stalls. Invalid layouts, overlap with ring
metadata, oversized budgets and cumulative-counter overflow are rejected.

The sink must consume or copy bytes before returning. A future DMA backend
must copy into separately owned staging memory before accepting frames; it
cannot retain a pointer that this primitive then clears. The caller provides
serialization, format/rate policy, clock, frame budget and cache maintenance.
The cumulative counter measures backend acceptance, not DAC playback.
It is not yet the original IOAudio2 shared status-page implementation.

## Executed checks

- Host C test: wrap order, sample preservation and clearing, guards, silence
  from retired buffers, backpressure, backend over-acceptance, overflow and
  invalid layouts.
- AArch32 soft-float cross-build: no unresolved runtime helpers.
- Actual A53/AArch32 execution on the partial PinePhone QEMU contract:
  the original probe drains wrapped frames into a RAM capture sink, stalls,
  resumes and checks source samples and guards. The host independently reads
  back all 16 output/guard bytes through QMP and verifies their exact values.
- The first run passed guest checks but failed host capture because its HMP
  file-save request did not create the expected file. The corrected runner
  uses structured QMP `pmemsave`; run002 passes and exits QEMU with status 0.
  Evidence was preserved separately for both runs.
- Final source suite: 9 CTests and 197 Python tests. The latter include
  rejection of corrupted samples/guards and incomplete guest evidence.

```sh
python3 scripts/run_pinephone_audio_ring_probe.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --out work/audio-ring-next
```

Use a new output directory. This diagnostic executes no Apple code, accesses
no card image or physical device, and emits no sound. See the
[evidence record](../validation/pinephone-native-audio-ring.json).

## Measured integration contract

### Measured original output profile

The private 4A102 kernel analysis identifies an initial 44,100 Hz,
two-channel, 16-bit linear PCM output: 4 bytes per frame, a 65,536-byte
buffer (16,384 frames), and a 512-frame safety offset. The original status
descriptor requests 24 bytes. Its first two 64-bit fields hold completed
frames and a completion timestamp; the third changes on stream startup.
The original completion path advances frames from reported completed bytes.
These facts guide the adapter, but the final callback ABI, mapped memory size,
cancellation and timestamp publication still need integration checks.

The measured 4A102 dependency is `IOAudio2Device`. Its original CoreAudio
client requires registry stream descriptions, user-client connection and
notification handling, a shared status mapping and stream memory mappings.
The existing Wolfson path additionally requires unavailable Samsung IIC/IIS
hardware, so acknowledging its reset is insufficient.

MeCCA also recognizes fixed legacy device names and explicitly seeks its
expected output hardware enum. The adapter must account for that ABI-visible
identity without misreporting which physical backend exists. The publisher
retains `WM8758 Output Device audio0` as the legacy ABI alias, gives it the
UID `AppleHV.NativePCM.Output`, and explicitly reports an unbound backend.
This does not emulate the Wolfson codec or imply physical output.

The matched CoreAudio client requires `device UID`, a nonempty
`output streams` array, and each stream's `starting channel`, `stream ID`
and complete `current format` dictionary. Its type-0 connection registers
a notification port and maps status memory type 0 (at least 24 bytes) plus
PCM memory type `0x10000000 + stream ID`. Selectors 0 and 1 start and stop
the stream. The client extrapolates sample position from the shared count,
timestamp and `mach_absolute_time`; this makes clock semantics part of the
interface. The publisher uses the original IOAudio2Device allocation,
metaclass, user client and status descriptor. Its PCM buffer is separately
allocated and mapped through the original client contract.

## Publication and startup evidence

The original `service.c` and Thumb entry wrappers publish one 44.1 kHz stereo
PCM output with a genuine 65,536-byte descriptor. Kernel calls are supplied
through `AhvAudioServiceBindings`; the public object contains no fixed
firmware addresses. Properties are complete before registration. The
experimental singleton fails visibly on incomplete initialization; graceful
unwind, repeated startup and teardown remain unvalidated.

The private prototype run publishes IOAudio2Device, opens its original user
client and maps stream 1. A separate read-only checkpoint run measures:

- device-list query status 0 and size 4 bytes;
- one device, ID 257;
- default-output query status 0 and selected ID 257;
- a nonnull MeCCA active-device object before the former failing access.

In the 75.46-second ordinary run, mediaserverd has 14 threads and its main
thread reaches the CFRunLoop after media-server initialization. This clears
the measured startup frontier, without proving all media operations work.
Inputs and the snapshot backing card remain unchanged; QEMU exits cleanly.
The framebuffer still shows console text.

The extracted source-tracked object reproduces publication and PCM mapping in
an 81.43-second private integration run. Its mediaserverd remains alive with
14 threads; that run's screenshot still shows console text. Source and card
hashes are unchanged and QEMU exits zero. The object matches the independent
build; firmware-specific addresses remain in ignored private bindings. The
latest completed full source suite at this checkpoint passes 9 CTests and 207
Python tests, including the display console-handoff checks
(`work/native-graphics-handoff-tests-002.log`). The separate display captures
in chapter 59 show the setup graphic on scanout across several swaps; they do
not change the console-only screenshot result for this audio run. The earlier
graphical boot ended on black after exposing a default-surface/scanout backing alias. The public
separate-backing fix passes its A-to-B-to-A host regression. A later mapped
descriptor capture verifies the setup image on scanout for sequences 3–8,
including copied nondefault surfaces and matching default backing from
sequence 5. A later trace shows the guest setting `current_surface` to null
and submitting a blank frame while the default backing retains setup pixels
and sampled power fields remain set; the reason is unknown. Stable graphical
startup remains unproven. The earlier visible QEMU run was closed, and a new
window is paused on the setup frame for inspection.
See [service evidence](../validation/pinephone-native-audio-service.json).

The publication adapter deliberately returns unsupported from stream start.
No start request was observed in that capture, so this rejection is source
behavior rather than an exercised playback result. The ring-transfer core
is not yet connected to the IOAudio2 clock/status page.

Build the source-only relocatable adapter with:

```sh
python3 scripts/build_pinephone_xnu_audio.py --out work/audio-service-next
```

## Remaining audio gate

Connect the validated buffer core to an actual timed sink, preserving the
original family/client contract. Validate stream start/stop, shared status
timestamps, sample delivery, timing, underruns and reopen.
Graphical startup remains a separate observed gate; physical codec/DMA,
speaker routing and microphone capture remain later hardware work.
