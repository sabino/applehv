# PinePhone native input building blocks

The accepted 4A102 physical integration is recorded in [touch gate 0](../../../docs/85-pinephone-touch-gate0.md):
the user verified unlock, app/Settings taps, Auto-Lock changes and pinch
enlargement in the synced offline Photos fixture. The bridge supplies real
monotonic timestamps and distinct stable finger identities, preserving each
identity across moves/order changes and release.
The sections below retain the earlier standalone-building-block context.

The read-only [native battery adapter](../../../docs/86-pinephone-native-battery-and-power.md)
uses `axp803_battery.c` for bounded sampling and `battery_native.c` for the
pinned original `IOPMPowerSource` factory/setters. The private builder's
`--native-battery` option requires the phone profile and monotonic touch module. Invalid gauge
samples retain the last published state; enabled ADCs supply mV and signed mA.
The native diagnostic also attempts read-only temperature sampling without
turning on clocks or sensors. Host tests use original synthetic fixtures.

## Exact-kernel input and power bindings

The existing native-input builder now selects 4A102 or 7E18 through the
original kernel SHA-256 in [the shared binding table](../../../specs/guest/native-bindings.json).
`input_bindings.py` and `touch_bindings.py` validate instruction state, entry
prefixes, HID methods, Z2 call sites, pointer references and object fields.
The accepted legacy mapper redirect has a separate prefix guard tied to
each exact derived-image hash. Unknown images and changed guards fail before
patching. The shared C sources consume generated numeric facts; proprietary
instructions, firmware payloads and calibration data remain in private inputs.

For 7E18, the button count moves to object offset `0xc0`, and OSObject release
uses virtual offset `0x14`. The power adapter reads the actual false-object
pointer slot, rather than the kernel export that points to that slot. Capacity
is percent/100, voltage is mV and current is signed mA in both builds. Portable
Goodix parsing, contact lifetimes, frame encoding and PMIC field policy remain
shared. C entry wrappers keep ARM state; portable computation uses Thumb,
with typed EABI memory helpers and fixed r9 in every compilation unit.

7E18's logical SPI start calls the ordinary IOService base start and publishes
the existing Apple SPI nub. It does not initialize Samsung MMIO, DMA, IRQ,
clock or power function objects. On the phone, publication requires the real
GT917S identity, valid configuration checksum and expected panel extents.
The original Z2 driver receives a software interrupt source attached to its
real workloop, and its ordinary frame parser and user-client queue still run.
The adapter tracks logical power, clock, selection and reset state. Opaque
firmware transfers are accepted only by guarded caller and bounded metadata;
unknown transfers return unsupported without entering Samsung transfer code.

The 7E18 iPhone firmware file contains `Z2F52,1`, while the legacy `multi-touch,z2`
name selects `Z2F51,1`. The reviewed 7E18 tree uses `multi-touch,n82` and family
ID 82 to select the same AppleMultitouchZ2SPI class with its shipped Z2F52
personality. The legacy binding keeps its Z2F51 name and ID 81. The private
tree includes only the logical buttons/SPI/touch nodes and the required
32-byte SPI configuration; no Samsung function or interrupt references are
added. Firmware bytes are never read, copied or logged by the responder.

`--usb-input-source-ma 900` explicitly supplies an independently reviewed
source budget and requires the phone battery adapter. The unchanged
`usb_input.c` policy applies only the accepted REG35 current field and REG2C
BC bit, monitors every two seconds, restores 500 mA before BC on failure,
retries failed restoration and never automatically reapplies the trial.
The native integration serializes bounded RSB transactions against shutdown.
A guarded BSD shutdown entry runs restoration before the original shutdown
body; the sealed 7E18 watchdog and recovery modules remain unchanged.

The 7E18 QEMU contact fixture completes the stock firmware/calibration/EXEC
sequence, then delivers down and up through the original Z2 frame parser and
enabled user-client queue with successful returns. `--touch-selftest` is
restricted to QEMU and is absent from the phone build. The physical Stage 4
run subsequently initialized the real GT917S and carried a private diagnostic
Home tap and slider gesture through the original enabled Z2 client, with each
frame acknowledged before replay advanced. That run exposed ARM alignment
faults when Clang combined the final two response-checksum bytes into an odd
address `STRH`; the responder now forces two byte stores and the host test
also supplies an unaligned response buffer. Human finger contact, visible
battery state, 900 mA readback and shutdown restoration remain separate phone
checks.

`goodix.c` is a bus-agnostic, bounded GT917S report reader and parser. The
caller supplies combined I2C register callbacks; reads use a 16-bit
big-endian register selector and repeated-start, at 7-bit address `0x5d`.
The probe verifies the four-byte product ID `917S`. The report path reads
status at `0x814e`: bit 7 marks a ready report, bits 0–3 give the contact
count, and bit 4 says the trailing key byte is present. Each contact is an
8-byte record with a 4-bit ID and little-endian X, Y and size fields. It reads
at most ten contacts plus the key byte; a zero-contact report still uses one
unused 8-byte contact slot, so its full report is 10 bytes. Status is cleared
only after the whole frame parses. The parser rejects unready, incorrectly
sized, oversized, over-count and duplicate-ID frames. No physical I2C or GPIO
access occurs in this module.

The viewport helper maps the panel's 720 × 1440 coordinates to the centered
2× 320 × 480 guest surface: panel rectangle `[40,680) × [240,1200)` maps to
guest `[0,320) × [0,480)`. It rejects touches outside that rectangle.

Board wiring follows the pinned U-Boot PinePhone DTSI at
[commit b46dd116](https://github.com/u-boot/u-boot/blob/b46dd116ce03e235f2a7d4843c6278e1da44b5e1/arch/arm/dts/sun50i-a64-pinephone.dtsi):
the Goodix device is on `i2c0`, address `0x5d`, with active-high PH4 interrupt,
PH11 reset, and 720 × 1440 coordinate extents. The local DTB decodes those
GPIOs through the main pin controller at `0x01c20800`, bank 7. The protocol
reference is Apache NuttX commit
[`026f77d9`](https://github.com/apache/nuttx/blob/026f77d940524addbd4b2b278f23765f3e45dd82/drivers/input/gt9xx.c);
its GT9xx driver probes `0x8140`, reads coordinate status at `0x814e`, parses
the ready/count fields and acknowledges a consumed report by writing zero.
The status key bit and 8-byte contact layout are cross-checked against the
[mainline Linux Goodix driver](https://github.com/torvalds/linux/blob/master/drivers/input/touchscreen/goodix.c).
This project contains an independent MIT implementation; it does not copy the
NuttX driver.

`a64_pio.c` is the first physical pin slice. It accepts PH4 as a GPIO input
and PH11 as a reset GPIO output through checked, injected 32-bit MMIO
callbacks. Configuration preserves all other pin fields, checks masked
readback, and sets PH11's output latch before switching its mux to output.
Any other pin is rejected. This permits a bounded PH4 polling path; it does
not configure the PH external-interrupt block, supply its GIC parent vector,
or perform Goodix I2C transfers. The official [A64 register map](https://linux-sunxi.org/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf)
places the main PIO block at `0x01c20800`.

## Earlier standalone binding boundary

The production integration now supplies bounded A64 TWI0 reads, polling
of Goodix readiness, contact lifetimes, original Z2 queue delivery and
original userspace/HID consumption. The standalone encoder and pin helpers
below retain their narrower scope; PH4 external-interrupt routing is not
required by the accepted polling route. See chapter 85 for executed bindings
and failure history.

A [4A102 static ABI review](../../../validation/pinephone-touch-delivery-abi-2026-09-25.json)
found that the original AppleMultitouchZ2SPI driver derives from IOService
through AppleMultitouchSPI, while this build's
`IOHIDEventService::dispatchAbsolutePointerEvent` is a `bx lr` stub. Feeding
Goodix coordinates to that pointer convenience method would discard them.
The original `MultitouchSupport.framework` maps user-client memory type `0`
as an `IODataQueue`, parses raw contact packets and calls the
`MultitouchHID.plugin` contact callback. That plugin creates digitizer HID
events. That review identified the path subsequently used by the physical binding.
The legacy headless QEMU tree still disables Z2; its contact acceptance comes from
physical trials, not a claim that the SPI2 QEMU variant passes.
The iPod QEMU's 24-byte `0x44` path header and 28-byte contact statically
match that framework's binary parser. Constructed down/release vectors and
checksums are recorded in the private evidence linked from the ABI record;
the subsequent native bridge delivers this format on the physical phone.

`mt44.c` is an original, freestanding encoder for that binary-path payload.
It converts one Goodix panel coordinate into the provisional N45 sensor
units and serializes explicit contact events with checked IDs, bounds,
lengths and payload sum. Its host regression compares one down and one end
against independently constructed iPod QEMU reference vectors; the AArch32
object also compiles with the Cortex-A53 freestanding toolchain. It does not
create down/move/end lifetimes from consecutive Goodix reports, enqueue into
the original user client, publish a matching Apple service, or prove a tap.
The fixed radius/density values come from the working QEMU iPod reference;
physical Goodix size is not yet calibrated to Apple's touch geometry.
Read-only [producer-boundary notes](../../../validation/pinephone-touch-delivery-abi-2026-09-25.json)
also map the original user client's type-zero queue descriptor and
notification port. The later native integration uses the original queue and
callback; physical unlock/tap/pinch confirm consumption.

## Current buttons, screenshots and recovery

The production mapping is Power → sleep/wake, Volume Up → Home and Volume
Down → the original screenshot chord. The chord handles held Home and retries
failed edges; [chapter 89](../../../docs/89-pinephone-screenshots.md) documents
the valid TIFF captures and the N45 gallery limitation. These are temporary
controls; volume adjustment remains unimplemented. The production native
poller arms WDOG0 recovery and timer IRQs pet it during normal operation;
BSD shutdown stops petting. [Chapter 83](../../../docs/83-pinephone-uart-clean-reboot.md)
records the UART clean-reboot and Jumpdrive path.

`watchdog_deadline.c` supplies an optional bounded early-boot policy for the
same `watchdog_irq.S` pet operation. It validates an already armed watchdog
through a checked Device mapping, requires the raw 24 MHz counter, and fixes
one 164-second cutoff before IRQ enable. Failed setup, counter inconsistency,
BSD shutdown, a changed watchdog configuration, or reaching the cutoff stops
petting. Reinitialization cannot extend the deadline. The private binding
must preserve r9 and publish its IRQ page after a barrier; mapping never runs
inside the interrupt. The default assembly retains the original 4A102 path.
Synthetic tests exercise mapping failures, shutdown, counter rollover, and
both sides of the cutoff; they do not establish physical boot or recovery.
