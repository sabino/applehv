# 15. Roadmap, dependencies and acceptance gates

Updated 6 October 2026. The primary profile is **iPhone1,1 / iPhone OS 3.1.3,
7E18 on the original PinePhone**. Milestones are ordered by evidence, not a
promised delivery date. [ADR-009](adr/009.md) makes native XNU the delivery
route. The accepted N45 and M68 1.1.4 profiles remain protected regression and
rollback references. Track A remains the software reference; Tracks B, C and
D are deferred alternatives. Their older work does not take priority over
the owner's 7E18 hardware goal.

## Track N: native XNU on the original PinePhone (active target)

The [native-port plan](21-pinephone-native-port.md#development-gates) defines
N0–N6. 7E18 now has physical SpringBoard, English lock/home UI, panel/touch/Home,
buttons, and owner-accepted clean Camera preview, shutter, thumbnail
and photo opening in Photos. Apple userland text remains unchanged. The owner
confirms the photo survives reboot. The later Power-slider test has owner
acceptance and uninterrupted UART: Camera cleanup and final storage drain
pass before the PMIC poweroff request. Full read-only recovery retains clean
root/data, all six earlier image hashes and protected regions; a fourth JPEG
decodes. [Halt acceptance](111-iphone313-native-halt.md). USB connectivity is
the main track. KVM is not a prerequisite.

| Gate | Current evidence | Acceptance still outstanding |
| --- | --- | --- |
| N0: feasibility | Original kernel entry/ABI and source survey; binary adaptation reaches real userspace | Exact public ARM source reconstruction and complete CPU compatibility are not claimed |
| N1/N2: diagnostics and foundation | Physical board firmware/DRAM/handoff, UART/recovery, display and selected timer/IRQ/MMU controls | Exhaustive architectural conformance remains separate |
| N3/N4: kernel and userspace | Physical 7E18 dyld/launchd and original SpringBoard; separate guarded profile and selector | Reliable repeated 7E18 boots and shutdown, with legacy profiles preserved |
| N5: interaction | 7E18 panel/touch/Home, English lock/home UI and owner-accepted Camera/Photos capture | Rotation, sensors, vibration, audio, USB and representative app/gesture coverage |
| N6: durable state | 7E18 owner photo/reboot and clean RB_HALT acceptance; full 1 GiB recovery, photos, clean bits/fsck and all 14 intervals pass | Repeated and interrupted-write durability; legacy acceptance remains separate |

The owner's current order and first acceptance tests are:

| Issue / order | Exact target | First acceptance test |
| --- | --- | --- |
| AHV-034, accepted | Clean 7E18 Camera persistence | Owner reopened the photo after reboot; full private-data readback independently decodes JPEGs and protected recovery passes. |
| AHV-035, accepted | Power-slider `RB_HALT` | Owner observes poweroff; continuous UART cleanup/drain/PMIC sequence and clean complete recovery pass without repair. Reset remains separate. |
| AHV-047, first current step | Direct EL2 WDOG0 restart after clean drain | One physical confirmation reached SPL 1.084 s after qualified EL2 entry and returned to the ordinary selector. Install the permanent final-only reset path in the normal profile; runtime watchdog stays off. |
| AHV-046, accepted | Back-buffer selector on the panel | Owner accepts stable selector and Volume/Power. New styling is AHV-050. |
| AHV-049, before USB grows | [Native driver RAM](115-7e18-native-driver-regions.md) | Boot with allocator frontier `0x50900000`; input and camera work from 64 KiB slots, USB has 128 KiB reserved, clean restart and protected recovery pass. |
| AHV-050, owner feedback | Plain `PinePhone iOS` selector | Base-only backend executes on the panel; owner visual acceptance of the new styling and post-staging protected recovery remain pending. |
| AHV-051, accepted | 7E18 battery UI | Owner accepts battery/charging on the daily eMMC profile; guarded registry attachment and enlarged-RAM binding have physical acceptance. |
| AHV-052, owner feedback | Manual 4A102 Camera input | Source-identical parent rebuild and manual candidate pass QEMU; a physical boot must remain free of the old diagnostic unlock/Camera replay. |
| AHV-053, owner feedback | 4A102 final halt | M68 pre-BSD Camera/USB cleanup and both exact legacy final-halt adapters pass ARM fixtures; physical poweroff and clean protected recovery remain pending. |
| AHV-036, main track | A64 MUSB peripheral → exact 7E18 IOUSBDeviceController → IOUSBDeviceFamily → stock AppleUSBDeviceMux | Two bounded physical boots pass enumeration, local Pair/Validate, `ideviceinfo` 3.1.3, syslog relay and AFC photo retrieval with the accepted hash; actual UDID is stable. Both need the authorized host restart. Automatic initial preflight, clean shutdown/unload, ten replug cycles and daily USB promotion remain open. |
| AHV-037, after USB services | Stock AppleUSBEthernetDevice; original CDC-ECM fallback | A real phone network interface and laptop exchange local IPv4 packets while AFC remains usable. Laptop gateway/DNS and controlled HTTP follow. |
| AHV-038, parallel sensor track | Accelerometer → stock rotation | Identify the real motion sensor, publish actual gravity samples through the exact 7E18 motion consumer, and rotate a stock rotation-capable app in both directions. |
| AHV-039, after motion | Ambient-light/proximity | Real light changes reach the stock consumer; covering/uncovering the proximity sensor produces genuine near/far transitions with prompt absent/error paths. |
| AHV-040, sensor track | Vibration | A bounded stock vibration request drives the real motor for its requested duration and always turns it off on cancel/close/shutdown. |
| AHV-041, hardware coverage | A64 codec behind the 7E18 audio stack | Stock playback produces an audible known tone through one declared output with truthful sample format/rate, bounded DMA ownership and safe stop. |
| AHV-042, after cheaper USB internet route | RTL8723CS / MMC1 SDIO → IO80211 | Read the real SDIO identity and calibration/firmware readiness; later stock Settings scan/join to an owned AP, DHCP and traffic. |
| AHV-043, research only | Bluetooth standard HCI versus stock CSR bring-up | An evidence-backed command/transport matrix identifies reusable standard HCI and CSR-specific dependencies; no connected-state or driver claim. |
| AHV-044, research only | EG25-G and CommCenter baseband protocol | Classify observed stock exchanges as AT, binary or unknown and map the EG25-G boundary; use only the modem's own identity. No cellular acceptance is implied. |
| AHV-045, paused by owner | Camera composition/upscale/still performance | On resumption, measure composition, 320×480→720×1440 presentation, still resampling and kernel JPEG separately before optimizing. CPU clock changes require permission. |

The earlier battery service-plane and enlarged-RAM entry-table failures are
resolved. The owner accepts the daily 3.1.3 battery/touch/Camera/Photos and
Power-slider shutdown with cold-boot photo persistence. The accepted profiles
remain preserved while USB uses a separate finite RAM-COW trial.
[Daily acceptance](../validation/pinephone-owner313-daily-2026-10-07.json),
[USB services and limits](../validation/pinephone-usb-local-services-2026-10-07.json).

USB acceptance includes `idevicesyslog` and AFC using ordinary private pairing
state. Stock 7E18 lacks the screenshotr service: `idevicescreenshot` needs an
authentic matching developer service image and its normal verification, or a
separately declared original screenshot service. Transport enumeration alone
does not establish that tool. No signed userland edits or pairing bypass are
part of this plan. See the [exact USB/Wi-Fi research](drafts/7e18-usb-wifi-feasibility.md).

Shared hardware code remains separate from bindings selected by kernel hash.
Unknown builds/layouts reject before output; absent hardware returns promptly.
Each passing step is committed locally. Hardware uses normal AHVBOOT staging,
boot and capture; UART remains running throughout every owner hand test.
Retain the full isolated 1 GiB rollback, write only private 7E18 data, and
preserve M68/N45, GPT and selector regions. Pause automount only for active
hardware work and resume it on pause or completion. Camera speed work is
deferred in favor of connectivity and hardware coverage.

See [current status](51-project-status.md), [touch](85-pinephone-touch-gate0.md),
[power](86-pinephone-native-battery-and-power.md), [brightness](88-pinephone-settings-brightness.md),
[screenshots](89-pinephone-screenshots.md) and [spinlocks](90-pinephone-spinlock-speed.md).

## Track A: reproducible legacy guest

**M0: research scaffold.** Deliver the buildable portable lab, offline tooling/tests, source pin, specifications, issue backlog and honest validation record. Exit: tests pass locally, no Apple material is distributed, unknowns are explicit. This release implements M0 within those limits.

**M1: reproduce the upstream N45AP baseline.** Build the pinned QEMU fork on a known Linux host, inventory authorized prepared inputs for exact build 3A101a, verify the machine name, capture complete logs and reach the same documented guest milestones. Exit: a second clean run reaches guest-rendered output and controlled input, with every preparation change recorded. If it fails, investigate the earliest difference instead of switching versions.

**M2: preserve the 4A102 M68AP reference.** The earlier iBoot experiment is
historical. The separate native 1.1.4 iPhone profile now has owner-accepted Home,
touch, Camera saving and hash-verified photos surviving reboot. Preserve its
artifacts and regress it when changing shared hardware code; it is not the
primary requested profile. [Accepted persistence](101-pinephone-camera-still-saving.md).

**M3: establish persistence and interaction quality.** Add clean reset/shutdown policy, work-image reopen tests, reliable button/touch release, framebuffer provenance and latency measurement. Exit: repeatable input and a verified durable state change without altering original inputs.

**M4: primary 7E18 integration.** The 3.1.3 profile is already on the physical
phone with separate exact-build adapters. Complete the ordered Track N gates
above, update the subsystem compatibility matrix and retain the accepted
legacy regressions. Baseband and radio behavior require their own measured
acceptance; local Home/Camera operation does not establish telephony.

## Track B: acceleration feasibility

**H0: measure the actual target.** Run the read-only host capability reporter on the original PinePhone's intended Linux/firmware configuration. Exit: stored host identity and capability report, with the difference between AArch32 EL0 and EL1 resolved.

**H1: build original supervisor-mode tests.** Establish a minimal guest entry, controlled exit and register/memory comparison under a reviewed software reference. Exit: tests have independent expected results and no Apple dependency.

**H2: accelerated conformance.** Run H1 on the target acceleration interface and extend coverage to the behaviors observed in the chosen guest. Exit: pass/fail inventory for privileged operations, translation, exceptions and floating-point state. A failed gate explicitly retains software execution.

**H3: firmware comparison.** Integrate an accelerated CPU path only after the state and device interfaces are complete. Exit: the selected guest reaches the same accepted milestones without hidden patches or semantic changes, and end-to-end measurements justify adopting it. No speedup is assumed in advance.

## Track C: Linux-free PinePhone host

**B0: safe physical diagnostics.** Use reviewed board firmware and a removable test medium to establish console, memory reservations, CurrentEL and recovery. Exit: reliable logs and a documented return to known-good firmware without touching production eMMC data.

**B1: synthetic isolated guest.** Implement exception handling, stage-2 ownership, timer/interrupt paths and one original MMIO test device. Exit: invalid guest accesses remain contained and teardown/reset works. The included QEMU-virt probe is preparation for this work, not its completion.

**B2: host storage and presentation.** Implement or explicitly obtain host display, touch and storage services. Exit: synthetic guest pixels and input roundtrip, durable work storage, supervised power/thermal behavior and recovery tests.

**B3: integrate the accepted Apple guest.** Reuse a proven guest model/engine through explicit adapters. Exit: the same acceptance record as Track A on physical hardware. Software execution remains permissible; hardware acceleration is claimed only if Track B passed.

## Track D: Android frontend

After M2/M3, profile a software engine on a representative Android device, choose a packaging approach and implement lifecycle/input/surface adapters. Exit: original guest output and controlled input with reproducible performance and work-image handling. AVF acceleration is a separate device/permission investigation, not a dependency of the first application.

## Critical dependencies and stop conditions

Use isolated experiments to avoid conflating unknown kernel and hardware behavior. M1 is the reference for M2. On the native route N1/N2 precede physical XNU experiments; N6 precedes durable-state claims. On the optional virtualization route H1/H2 precede accelerated firmware work and B0/B1 precede physical guest integration. M3 remains the reference storage/interaction gate.

Stop an experiment when original input hashes change unexpectedly, an unreviewed hardware write is required, host memory isolation is uncertain, the guest identity is unknown, logs show an unexplained semantic mismatch, or the run exceeds its explicit resource budget. Preserve evidence and return to the smallest failing test.

## Definition of done for a firmware profile

The machine/build pair has exact artifact identity, declared boot entry, a complete modification/substitution record, repeatable console and frame evidence, controlled input, documented storage behavior, measured limitations, and a regression command. “It displayed an Apple logo once” is not the exit criterion.

## Prospective firmware targets: read-only study

AHV-057 completes the owner's 7 October [actual-firmware comparison](121-next-ios-target-feasibility.md)
of iOS 6.1.x, 10.3.4 and arm64 12.5.7. Rank **3GS 6.1.6 → iPhone 5 10.3.4 →
iPhone 5s/6 12.5.7**. Selectable CPU compositing survives in the inspected
3GS/4, iPhone 5 and 5s userlands, and every inspected kernel uses 4 KB pages.
Fresh keybags, target framebuffer contracts and privileged-register semantics
remain acceptance gates; C additionally has an actual SEP endpoint dependency.

This is a research recommendation, with no new port, boot or support claim.
The primary 7E18 hardware order and protected M68/N45 profiles remain intact.
After a separate porting instruction, the first suggested gate is isolated
10B500 kernel UART/timer/reset in QEMU, followed by fresh-keybag persistence and
stock backboardd CPU frames. Every inspected restore root exceeds the accepted
1 GiB window; a later physical candidate needs a separate reviewed storage plan.
