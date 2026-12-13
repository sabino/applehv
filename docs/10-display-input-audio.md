# 10. Display, input, audio and frontend contracts

Current native execution presents original software-rendered 320×480 frames
at 2× scale in a centered 640×960 viewport on the 720×1440 panel: offsets
40 horizontally and 240 vertically. Touch uses that inverse transform.
[Display](59-native-display-service.md), [touch](85-pinephone-touch-gate0.md),
[brightness](88-pinephone-settings-brightness.md) and
[screenshots](89-pinephone-screenshots.md) describe physical results. Audio
publishes a provider but playback remains unsupported. Generic frontend and
optional emulator policies below are design contracts, not additional support
claims. The illustrative 2.25× layout is not the production transform.

## Preserve guest rendering

The frontend should present pixels produced by the guest. It must not redraw an imitation home screen and describe that as an iOS boot. The early display milestone is a guest-originated framebuffer with a verified location, format, dimensions, pitch and lifetime.

A framebuffer path is not equivalent to a working GPU. Identify whether the selected guest configuration uses CPU composition, device commands or a mixture. Any renderer-selection configuration or omitted graphics device belongs in the modification record. A software-composited result is useful but must be named accurately.

## Presentation boundary

The proposed native presentation API accepts an immutable frame descriptor: width, height, pitch, format, guest frame identifier, guest timestamp and a bounded data view or completed copy. Format changes and framebuffer relocation create a new descriptor generation. The host must never retain an unsafe pointer into memory that can be freed or remapped by the execution backend.

Initially copy complete frames. Dirty-rectangle tracking and zero-copy sharing are later optimizations that need correctness tests. Distinguish guest scanout changes, host frame submissions and actual presentation; counting repeated submissions of the same pixels can make an idle display look fast without making the UI responsive.

## Aspect-ratio policy

For an illustrative 320 x 480 guest surface and 720 x 1440 host surface, aspect-preserving scale is `min(720/320, 1440/480) = 2.25`. The displayed image is 720 x 1080, leaving 180 host pixels above and below. This is a proposed layout calculation, not a measured firmware mode.

For a general transform with scale `s` and offsets `(ox, oy)`, map host input to `gx=(hx-ox)/s`, `gy=(hy-oy)/s`, then apply the chosen guest rotation. Reject contacts outside the active area rather than clamping them into accidental edge taps. Keep one transform for rendering and inverse input mapping, and test all corners and rotations.

## Touch and button semantics

A host input event contains a stable contact identifier, phase, position and monotonic timestamp. The adapter translates it into the virtual digitizer protocol and timing. It must generate release/cancel events on host focus loss, application pause or disconnect; otherwise the guest may retain a stuck finger.

Begin with one pointer and one verified gesture. Add multi-touch only when the transport supports independent contacts and an application-visible test proves they work. Receiving two contact records is not the same as a successful pinch gesture. Home, power and volume buttons are separate virtual inputs with explicit press/release and repeat policies.

The frontend never forwards host keyboard shortcuts, physical modem controls or power commands by accident. A diagnostic UI must distinguish guest controls from host exit and recovery controls.

## Linux and Android packaging

The preferred future Linux frontend is a small native window/surface implementation, with Wayland/EGL or another explicitly selected presentation layer. A heavy desktop toolkit is not a core dependency. The current reference experiment can use QEMU's own window while device behavior is being validated.

Android should remain a thin lifecycle and surface layer over a native engine. The first APK target is software execution, with device-specific performance measurement. On pause, stop accepting input, release contacts, quiesce execution and apply a reviewed persistence policy. Do not assume a stock application has direct `/dev/kvm`, EL2 or arbitrary AVF access; R06 records the relevant research boundary.

No Android Activity, JNI adapter, Wayland client or guest-frame renderer is implemented in this release. Their contracts are intentionally specified before skeleton files are presented as working frontends.

## Audio and networking

Audio needs a guest-visible device path that actually receives samples, a clock-domain strategy and a host playback adapter. Specify sample format, channels, rates, buffering, underrun behavior and pause/resume. A driver starting successfully is not evidence that audio has been produced.

Network access is disabled by default. Any future network adapter must state whether it emulates a guest device or substitutes another transport. Keep early guests off untrusted networks and avoid real accounts. Production telephony, SMS and emergency calls are not acceptance goals for this research milestone.
