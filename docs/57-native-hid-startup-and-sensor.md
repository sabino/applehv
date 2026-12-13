# 57. Native HID startup and the PinePhone sensor path

Historical experiment record. Later physical results supersede statements
about absent interaction or clean reboot; see [buttons](84-pinephone-native-buttons.md) and [touch](85-pinephone-touch-gate0.md)
and [current status](51-project-status.md). Per-run limits below still apply
to those experiments.

AHV-020 now has a measured explanation for the SpringBoard HID readiness
wait and a separate control that clears it. This is a native startup
milestone, not a rendered SpringBoard session or functional light sensor.

## Baseline evidence

Two headless 90-second baseline runs use the retained snapshot backing card.
The first captures every SpringBoard user stack but cannot follow callers
past the first page. The second extends the read-only walker to translate
each frame's page through the owning task's pmap. Each translation checks
resident small-page descriptors, kernel shadow agreement and physical RAM
bounds. Frame chains are monotonic, limited to 32 frames in a 64 KiB window,
and no guest code, registers or memory are modified. A synthetic control
checks a frame pair crossing pages and rejection of a wrong shadow mapping.
All five SpringBoard user-stack captures succeed in the second run.

The main thread waits in HID session initialization during application
startup. The same worker whose kernel stack reaches AppleISL29003 has this
user call chain: HID session thread, service-set traversal, service
registration, ALS state setup, HID service open, IOKit connection method,
Mach message. Exact library analysis shows the worker signals readiness
only after these registration calls return. Its kernel-side sensor call
is blocked on a shared legacy IIC controller queue. Other kernel threads
also wait on that controller; this does not identify a sensor register
failure or prove that this particular transfer reached hardware.

The old sensor can register from its Apple tree node without first proving
a working sensor transaction. Advertising it as available on the native
board therefore draws the original HID initialization into unsupported
legacy hardware.

## Sensor-absence control

A private baseline tree copy omits exactly the `als,isl29003` child under
`arm-io/i2c0`, preserving every other tree record, and updates the boot
argument's tree length. It does not include the earlier power-gating
experiment. The explicit dependency inventory gains no missing targets.
Image, kernel and native module hashes match the baseline. There is no
SpringBoard or framework modification and no fabricated sensor reading.

After the same 90-second observation window:

- SpringBoard has seven threads, compared with five in the baseline.
- Its main thread has left the HID readiness wait and reached
  GraphicsServices' event loop inside UIKit application run.
- The HID worker has passed registration/signaling and reached its own
  CoreFoundation run loop.
- The unsupported AppleISL service is absent; the buttons HID client still
  attaches. Other legacy IIC clients are not established as working.
- Both observed run-loop threads wait for Mach messages, which is expected
  at an idle snapshot. This does not prove input delivery or responsiveness.
- Captured display pixels remain XNU verbose text. No native graphical
  session, touchscreen or app interaction is demonstrated.

The run exits through QMP after 94.80 seconds including capture. All input
and backing-card hashes remain unchanged. Quiet storage tracing is enabled;
absence of routine write records is not evidence of no guest writes.

This is a controlled declaration that the old Apple sensor is unavailable,
not implementation of the PinePhone's replacement sensor. Keep the working
iPod reference and baseline native stage intact.

## Native replacement reference

The user identified Linux's [stk3310 driver](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/iio/light/stk3310.c).
It explicitly includes STK3335 support, chip ID `0x51`, light/proximity data,
gain, integration time, proximity thresholds/interrupts and suspend/resume.
Its Linux regmap, IIO, locking and IRQ interfaces need native equivalents;
it is not an XNU-loadable driver. Retain its GPL-2.0-only provenance if
adopting implementation code.

At the same revision, the [PinePhone device tree](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi)
uses `sensortek,stk3311` for the light/proximity node on I2C1, address
`0x48`, falling-edge PB0 interrupt. The shared driver supports both names;
that compatible string alone does not identify the fitted silicon. Read
and validate chip identity when real hardware access is authorized.
The [binding](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/Documentation/devicetree/bindings/iio/light/stk33xx.yaml)
lists the supported compatibles. These three exact-revision files were
inspected locally; no Linux driver was copied into the implementation.

## Next acceptance

### Buttons and wake

The 4A102 prelinked AppleM68Buttons binary has now been inspected for the
current N45 tree. A private analysis copy changes only malformed prelink
container metadata so Mach-O tools can read it; the code section is identical
to the hash-pinned kernel input. Its `buttons,n45` startup chooses exactly two entries,
`hold` and `menu`. After the original GPIO interrupt and debounce path reads
a changed pin, it calls the inherited HID dispatch with page `0x0c` and usage
`0x30` for hold or `0x40` for menu. The M68 profile also admits usage `0xe9`
and `0xea` for volume. This is measured in the local original 4A102 binary;
the S5LBox later-firmware button model was used only as comparison.

The source-tracked [HID sink](../platform/native/pinephone-xnu-input/hid.c)
now translates the existing Power/Home source mapper to this exact event
contract. It obtains the original clock timestamp through an injected binding,
rejects N45 volume events, and propagates dispatch failures so an undelivered
edge can be retried. Its synthetic host test and an ARM/Thumb soft-float
cross-build pass. The binding still needs a verified live AppleM68Buttons
instance, a safe XNU work-loop callback, and a QEMU key transport. No guest
button event or display wake has been observed. A later physical backend must
read the PinePhone's actual Power/volume sources and preserve their release
edges; the current source mapper is not a physical button driver.

The acceptance test is a bounded QEMU run that starts with the measured
SpringBoard blank, injects a Power or Home press and release through the guest
HID service, records the LayerKit unblank request, and verifies a nonblack
scanout frame. Keep the input/card hashes and source run classification.

Continue native display wake and input integration using the graphics
dependencies in [chapter 55](55-native-graphics-dependencies.md) and physical
backend references in [chapter 56](56-pinephone-display-source-map.md).
For sensor support, first implement bounded A64 TWI operations and explicit
NACK/timeout propagation, then probe the real sensor identity and data,
then expose valid ALS events through the original HID interface. Device
absence must complete promptly without blocking other HID services. A
synthetic QEMU sensor must be labeled as such and exercise both working
and failing bus paths; it cannot prove physical sensor operation.

## Verification

All three bounded runs ended normally through QMP; no physical media or
PMIC settings were touched. `make test` passes 7 CTests and 191 Python
tests. [Compact evidence](../validation/pinephone-native-hid-startup.json)
records input/run/helper hashes and source provenance. Private page-table
addresses, frames and exact binary analysis remain in ignored work space.
