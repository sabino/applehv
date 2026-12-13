# 51. Project status and priorities

Updated: 7 October 2026. This is the current summary; dated chapters retain
individual experiments and their limits. [Validation history](19-validation-report.md)
contains the detailed results.

## Target and profiles

The requested system boots an adapted original XNU directly on the original
PinePhone and runs original iPhone OS userspace. The primary physical profile is
**iPhone1,1 M68AP, iPhone OS 3.1.3 / 7E18**. The retained 1.1.4 N45AP and M68AP
profiles provide regression evidence and rollback. An interactive 1.1.4 M68AP iPhone
profile now reaches its stock activation/emergency screen with user-confirmed
slider/information-panel touch. An isolated QEMU activation candidate reaches
the stock lock screen without the waiting alert; the physical candidate now unlocks to the home screen with user-confirmed
Settings and Photos touch. The 1.1.4 stock Camera now has owner-confirmed live
preview, genuine VGA JPEG saving and hash-verified photos surviving reboot.
[Camera saving acceptance](101-pinephone-camera-still-saving.md) and the
[queue-depth result](102-pinephone-camera-render-rate.md) are preserved.
Stock M68 lock-screen screenshot saving and automatic PNG extraction now
pass. The owner now accepts 3.1.3 Camera preview, shutter, thumbnail and photo
opening in Photos and reopening after reboot. Private-data recovery independently
decodes three saved JPEGs and three PNG screenshots. Telephony and a complete
usable phone remain unestablished. QEMU is
the debugging/reference environment; the native phone has no Linux host.

| Environment | Established | Remaining limits |
| --- | --- | --- |
| N45AP/S5L8900 QEMU reference | Interactive original SpringBoard, touch/keyboard and partial CPU graphics | App regression, networking and long-session coverage |
| Partial PinePhone QEMU model | Adapted original XNU, timer/IRQ/MMC2, root read-only/data writable, userspace/framebuffer consumers, clean reboot controls | Incomplete board model, intermittent early resets, headless tree disables Z2; the SPI2 variant can abort before touch |
| Physical PinePhone | Original SpringBoard and apps, unlock/taps, Power blank/wake, Home, pinch on a synced offline photo, Settings brightness and battery publication | Systematic app/keyboard/gesture coverage, matched app-speed benchmarks, full suspend, audio playback, Wi-Fi/modem and GPU acceleration |
| Separate M68AP profile | Physical HOME unlock, Settings/Photos touch, stock screenshots, Camera live preview and genuine saved photos surviving reboot; clean data fsck and protected-region checks pass | Systematic app regression, image quality, additional camera modes and phone peripherals remain open |
| M68AP 3.1.3 / 7E18 (primary) | Physical launchd/storage and panel/Z2/Home; English lock/home UI. Owner accepts Camera/Photos persistence, battery/charging, enlarged-RAM touch/Camera and clean Power-slider poweroff. SD-free eMMC COW Camera/Photos/full poweroff and complete two-loader handoff comparison now pass with protected recovery. One direct EL2 restart and the back-buffer selector pass | Operation is slow; speed work paused. Daily production promotion and both legacy SD-free menu entries remain pending; the recent COW photo is RAM-only. Native USB enumeration, stock rotation and repeated restart acceptance remain open |

## Implemented and checked on the phone

| Capability | Current behavior and evidence |
| --- | --- |
| Boot and display | Board firmware and AArch32 handoff enter the adapted XNU; native display presents original 320×480 software frames on the 720×1440 panel. Earlier console/display checkpoints are in chapters 68–83; interactive evidence is in [85](85-pinephone-touch-gate0.md). |
| Touch | Goodix contacts feed the original Z2/user-client/HID path with monotonic 24 MHz timing and distinct stable finger identities. Trial 18 recorded 439 frames, 123 with two active contacts, and the user confirmed pinch enlargement. [85](85-pinephone-touch-gate0.md) |
| Buttons | Power sends sleep/wake, Volume Up sends Home, Volume Down schedules the original screenshot chord. These are temporary mappings, not audio-volume controls. [84](84-pinephone-native-buttons.md), [89](89-pinephone-screenshots.md) |
| Brightness | Original Settings requests reach the native display setter. OS 0..1000 maps to the visible PWM range 189..1000; explicit blank/stop still reaches zero, and wake restores the requested level. Trial 18 confirmed the visible minimum and full blank/wake. [88](88-pinephone-settings-brightness.md) |
| Battery | A read-only AXP803 adapter publishes a real original IOPMPowerSource. Original SpringBoard consumption was verified in QEMU; physical capacity, charging, voltage/current and external power were measured. USB sustains dimmed idle/brief wakes, while the initial bright lockscreen can draw from the battery. Native temperature remains unavailable. [86](86-pinephone-native-battery-and-power.md) |
| Offline Photos | A genuine synced Photo Database exposes the original numbered grid without network. The Camera Roll fixture is hidden by N45's camera-capability gate; the synced fixture is visible and pinch accepted. [87](87-pinephone-offline-pinch-fixture.md) |
| Screenshots | Volume Down saves original 320×480 TIFFs under mobile/Media/DCIM/999APPLE on N45 and now M68. Recovery extraction preserves TIFFs and generates pixel-identical PNGs. [M68 preference and physical capture](97-m68ap-screenshot-preference.md). They **do not appear in N45 Photos**: Camera Roll is hidden and extraction does not import them into the synced database. [89](89-pinephone-screenshots.md) |
| Spinlock exchange | Original ARM LDREX/STREX helper runs in original processes on QEMU and the phone. Launch callbacks replace the PID scan; the current phone session records 35 installations beginning before the UI. Historical idle median SWP traps fell from 964/s to 1/s. The user reports a faster feel after waiting but slower initial boot behavior. Physical OFF/ON timing shows much lower trap rates without a consistent mean frame-gap improvement; startup diagnosis and SMP contention remain pending. [90](90-pinephone-spinlock-speed.md) |
| Rear camera | 1.1.4 stock Camera live preview and two genuine VGA JPEGs surviving reboot are accepted; increasing its queue from two to six improves measured selection throughput. The owner accepts 7E18 preview, shutter, thumbnail, Photos and reboot persistence; three real saved JPEGs decode from private data. Its 1600×1200 output is resampled VGA. [100](100-pinephone-camera-app-bridge.md), [101](101-pinephone-camera-still-saving.md), [102](102-pinephone-camera-render-rate.md), [110](110-iphone313-camera-port.md) |
| Storage and recovery | Root stays read-only; writes are profile-specific and bounded to private data. Full post-run copies pass hashes, clean-bit and fsck checks for accepted runs. The physical selector defaults to 3.1.3 and retains one-shot Jumpdrive recovery; the owner's current 3.1.3 session has timed recovery disabled. [82](82-pinephone-power-and-hfs-integrity.md), [83](83-pinephone-uart-clean-reboot.md), [109](109-iphone313-stage4-and-selector.md) |

The preserved 4A102 production launch session's full 512 MiB recovery copy has
SHA-256 `01af4363f7dfb2d009dac12dc7419ca769645054c351fc9d810bd349f88c0e16`.
Read-only fsck exited 0, its clean bit remained set, and the root remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Twelve screenshots were extracted. The session records 35 installations and
no panic or queue-full/request-failed marker. These checks establish the
exercised clean-reboot path, not sudden-power-loss durability.

Production profiles keep boot/runtime watchdogs off. Explicit trials arm
WDOG0 at initializer entry and pet it from XNU's timer without a runtime
deadline; the drained final-restart fallback remains separately enabled.
The normal build has no diagnostic wake pulses. Recovery uses the Omega2
UART and Jumpdrive; see repository
[operator instructions](../AGENTS.md). Never access a partition for writing
simultaneously through Jumpdrive and the host USB mount.

## Work in progress and next acceptance

Retained Tow-Boot boots SD-free eMMC Jumpdrive and the owner-accepted 7E18
COW Camera/Photos/full-poweroff trial. The unchanged SD still overrides it.
Both loaders complete the identical native-RSB handoff snapshot; the
26-record diff and original captured-state preservation fixtures pass.
Post-SD recovery passes 14 protected intervals/265 boot files, clean 7E18/FAT
and unchanged protected OS/SD bytes; UART is released and automount restored.
Daily production promotion, legacy eMMC Camera admission/menu tests and
native USB enumeration remain the next gates.
[eMMC status](119-pinephone-emmc-boot.md) and
[handoff diff/driver policies](120-pinephone-firmware-handoff.md).

The owner's main track is 7E18 USB connectivity and hardware coverage. Camera,
reboot persistence and clean Power-slider poweroff are accepted. The clean
H1ISP/JPEG providers leave Apple userland text unchanged. Continuous UART now
captures successful Camera restoration and final storage drain before the PMIC
poweroff request. Full recovery retains clean root/data without repair, four
decodable JPEGs, three PNGs, and all protected M68/N45/GPT bytes. The six earlier
image hashes match. The initial Camera test's UART gap remains historical;
the later halt test has uninterrupted coverage.
[Halt acceptance](111-iphone313-native-halt.md). Implement MUSB behind the
exact IOUSBDeviceController ABI and stock AppleUSBDeviceMux.
First acceptance is laptop enumeration and ordinary lockdownd pairing, followed
by syslog and AFC photo readback. Screenshot service availability is a separate
stock-userland gate. USB networking follows USB device acceptance.
Camera speed work is paused; CPU clock stays unchanged. Sensor work runs in
parallel in separate files. M68/N45 remain protected. Timed watchdogs stay
disabled; capture stays open for each manual test and automount resumes whenever
hardware work pauses. Current recovery exports are read-only.
[Camera candidates and next acceptance](110-iphone313-camera-port.md).

One research-only subagent completed the
[USB/Wi-Fi ranked draft](drafts/7e18-usb-wifi-feasibility.md). Native USB/usbmux
precedes USB networking, then SDIO Wi-Fi. The current order and first tests are
in the [7E18 roadmap](15-roadmap-and-acceptance.md) and backlog AHV-036–046.
AHV-046 records the owner's paused-selector blinking video.

The owner now accepts AHV-046's stable back-buffer selector and Volume/Power.
The new fitted `PinePhone iOS` title and base-only DE2 background execute on
the panel, with explicit visual hand acceptance still pending. The corrected
AHV-049 RAM reservation and AHV-051 battery registry trials now pass owner
touch/battery/Camera/Photos gates and protected recovery. The first stalled
reservation trial is historical; production promotion remains separate.
The M68 no-Camera-replay/cleanup/halt trial passes manual Camera,
battery/charging and full poweroff; N45's battery/lock/home/full-poweroff trial
also passes. Each has continuous UART and protected recovery. Daily legacy
eMMC menu and Camera rail admission remain unaccepted; automount is restored.
[Owner-feedback handoff](116-owner-feedback-and-profile-recovery.md) and
[trial acceptance](117-trial-boot-watchdog.md).

1. **Separate M68AP profile (AHV-026):** retain the N45 native entry and its
   volumes, with a distinct logical root/data disk and one-shot boot entry.
   QEMU now installs guarded lockdownd and SpringBoard runtime decisions and
   reaches the stock lock screen without the waiting alert. Clean reboot, data
   fsck, unchanged root and unchanged N45 hashes pass. The physical candidate
   now unlocks to the home screen with Settings and Photos touch confirmed.
   M68 stock screenshot saving and extraction now pass (AHV-029); the user
   reported a temporary pause after capture, with no measured cause.
   [Screenshot evidence](97-m68ap-screenshot-preference.md). Rear-camera Gate 0,
   native buffer capture, stock Camera preview and durable still saving now
   pass for 1.1.4. Preserve those profiles while completing 7E18 shutdown and
   connectivity; its Camera and owner-confirmed photo persistence are accepted.
   [Preview checkpoint](98-pinephone-camera-exposure-preview.md).
   [Native capture](96-pinephone-camera-capture.md).
   [91](91-pinephone-m68ap-profile.md), [research](92-iphone-offline-preservation-research.md),
   [test handoff](93-m68-activation-test-handoff.md)
2. **Spinlock speed (AHV-025):** the measured user SWP hotspot is the first
   performance target. The original ARM exclusive helper and transactional
   installer pass host, original EL0 CPU and original-process QEMU checks.
   Launch callbacks now install before the UI; the current physical session
   records 35 installations. Repeatable OFF/ON frame-gap/timer-lateness timing
   is complete, with much lower traps but no consistent mean frame-gap gain.
   The user-reported cold-start slowdown remains open; no app-speed
   multiplier is established. [90](90-pinephone-spinlock-speed.md)
3. **Boot reliability:** reproduce intermittent QEMU early resets with exact
   inputs; fix the SPI2/touch-tree abort and retain the passing normal boot
   and clean-reboot controls. QEMU results do not imply physical peripherals.
4. **Representative app and input coverage:** record Settings, Photos,
   Calculator, Notes, keyboard/editing and repeated gesture behavior. A
   responsive app tap is not comprehensive app validation.
5. **Power and platform completion:** measure longer UI workloads, validate
   native sleep/resume and thermal readings, then audio playback, Wi-Fi,
   modem and GPU work against explicit driver contracts.
6. **Full iPhone profile and installation:** preserve N45 as the comparison;
   extend M68 separately and verify a standalone native cold-boot workflow.
   The current route uses the SD recovery selector and private eMMC boot
   files. It is not a redistributable firmware image.

## Source, checks and evidence boundaries

No exact public XNU 933 ARM source tree was established. The retained original
kernel is adapted through original native modules and private, hash-pinned
bindings. Nearby public desktop XNU and later ARM trees are references, not
proven replacements. [Source survey](50-xnu-source-options.md)

The latest source checks pass **39 CTests, 465 Python tests and the repository
audit**.
Host tests and cross-builds are separate from CPU, QEMU consumer and
physical execution. Detailed per-run counts in dated chapters remain their
historical counts. Generic SWP emulation's broader fault/COW/concurrency
limits remain open. The hot-lock helper removes most measured idle trap
overhead, but its end-to-end app speedup remains unquantified.

Private firmware, extracted resources, derived images, full logs and rollback
copies remain outside git. No PMIC configuration or CPU clock changes were
made for the accepted battery/brightness/gesture trials. There is no verified
backup of the old postmarketOS installation, which was replaced at the user's
explicit instruction. Current root/data recovery copies cover subsequent
experiments. [Installation record](75-pinephone-emmc-preparation.md)

The 1 October M68 home-screen run passes clean reboot, data fsck exit 0 and
unchanged M68/N45 roots. Screenshot recovery found no saved TIFFs. Rear-camera
Gate 0 passes identity; AHV-028 also passes a native VGA UYVY capture, state
restoration, clean reboot and unchanged full storage hashes. Camera app
capture and the frame bridge remain open. [Identity](94-pinephone-camera-gate0.md),
[capture evidence](96-pinephone-camera-capture.md).
[Physical evidence](91-pinephone-m68ap-profile.md#physical-home-screen-acceptance-1-october-2026).
