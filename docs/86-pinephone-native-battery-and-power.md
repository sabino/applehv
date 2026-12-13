# 86. Native battery state and USB input measurements

The native AXP803 adapter publishes a genuine `IOPMPowerSource` through the
original 4A102 kernel factory, attached to the existing button provider. It
polls already configured RSB hardware, without changing PMIC registers or CPU
clocks. The battery code supplies no write callback. Firmware inputs, private
images, full UART logs and recovery copies stay under ignored `work/`.

## Original consumer contract

Ghidra verifies the original kernel factory at `0xc013ee74`, initialization at
`0xc013ee94`, property setters at `0xc013f1b4`–`0xc013f35c`, and `updateStatus`
at `0xc013f0ce`. The factory returns the real class and initializes its property
dictionary. The adapter populates it, calls `updateStatus`, then registers the
service; later updates copy changed properties into the registry and send the
original `0xe0024100` change message. The
[binding specification](../specs/guest/4a102-power-source-bindings.json) pins
sixteen-byte entry hashes and the Boolean indirection. The builder rejects
changed prefixes before producing a private image.

The phone's SpringBoard SHA-256 is
`d78174c08b6dbdd0638b6a3e01774c13f1a2f9087176bd1c1212e14ae1fcabed`.
Its ARM initializer at `0x10014` matches `IOPMPowerSource` through
`IOServiceAddMatchingNotification` with `IOServiceFirstMatch`. Callback
`0xc9a8` reads each matched service and registers interest notifications.
The property reader at `0xc46c` calls `IORegistryEntryCreateCFProperties`,
reads `CurrentCapacity` directly as a percentage, and stores it at
`SBUIController + 0x20`; `IsCharging` and `ExternalConnected` go to bytes
`+0x24` and `+0x25`. It also reads `CapacityEstimated` and `AtCriticalLevel`.
The kernel binding therefore publishes percentage capacity with maximum 100,
rather than supplying mAh to this phone consumer. This differs from the
related desktop header's capacity convention. Its voltage/current units and
publication sequence agree with Apple's
[IOPMPowerSource header](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-1228.15.4/iokit/IOKit/pwr_mgt/IOPMPowerSource.h).

The Mach-O analyzer had missed several ARM functions. A private extraction
of the mapped segments, with verified base `0x1000`, ARMv6 little-endian
instructions and entry `0x10014`, supplied complete Ghidra control flow.
No Apple code or extracted resource is included in the repository.

## Read-only sample and reporting policy

`axp803_battery.c` reads only `00`, `01`, `B9`, `82`, `30`, `35`, and
`78`–`7D`. The independent decoder follows the
[AXP803 revision 1.0 datasheet](https://files.pine64.org/doc/datasheet/pine64/AXP803_Datasheet_V1.0.pdf)
(register tables on pages 49, 60–63, 71–74 and 79), cross-checked against
Linux v6.12's
[battery driver](https://github.com/torvalds/linux/blob/v6.12/drivers/power/supply/axp20x_battery.c),
[ADC driver](https://github.com/torvalds/linux/blob/v6.12/drivers/iio/adc/axp20x_adc.c),
and [USB power driver](https://github.com/torvalds/linux/blob/v6.12/drivers/power/supply/axp20x_usb_power.c).

| Published information | Interpretation |
| --- | --- |
| Installed battery | `REG01` battery detection valid and presence bits |
| Capacity | `REGB9` valid bit and a value no larger than 100 |
| External power | `REG00` ACIN or VBUS presence |
| Charge capable | Matching presence and usable-power bits in `REG00` |
| Charging | `REG00` net battery-current direction; `REG01` charger activity alone does not imply net charging |
| Voltage | 12-bit `REG78/79`, scaled to mV; published only when its ADC is enabled |
| Current | 12-bit charge minus discharge ADC values, in signed mA; published only when enabled |
| VBUS limit diagnostic | `REG35[7:4]`; `REG30` instead controls the input path, hold voltage and BC default |

A failed transfer, invalid detection or invalid capacity leaves the previous
published sample intact. Before the first valid sample, no source is created.
`CapacityEstimated` is false. Warning and critical flags are explicit adapter
policy: warning at 10% or below while external power is unusable; critical
below 3%, released at 5% or when usable external power returns. An absent
battery never produces a critical flag. Disabled ADC data is not published
as a measured zero. No runtime estimate, cycle count or nominal battery mAh
is invented.

The temperature diagnostic checks the A64 THS module clock, bus clock/reset,
sensor enables, calibration and raw data before converting a sample. It does
not turn on the sensor. The register locations and conversion are checked
against Linux's
[A64 CCU driver](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)
and [thermal driver](https://github.com/torvalds/linux/blob/v6.12/drivers/thermal/sun8i_thermal.c).
`-1` in the UART temperature fields means unavailable, not minus one degree.

## Synthetic and original-userspace validation

Host tests exercise signed discharge current, ADC enable flags, absent battery,
invalid gauge/detection, failure at every read, unchanged output on failure,
all VBUS limit encodings and critical hysteresis. Original synthetic fixtures
also test binding-prefix rejection and the QEMU read-only register path.
QEMU patch 55 adds an explicit `battery-test-state` property: 0 retains the
existing unsupported reads; 1–5 provide charging, discharging, critical,
invalid-gauge and full fixtures. Test states also explicitly disable the THS
clock. These are synthetic inputs, not analog hardware emulation. Attempts
to write gauge values and unsupported registers still fail in both security
views. The source lock pins the exported patch and its resulting tree.

The exact phone candidate passed QEMU registration, framebuffer attach and
UART clean reboot. Hardware breakpoints in the unmodified SpringBoard reader
confirmed the stored states `(37, charging, external)`,
`(36, not charging, unplugged)` and `(100, not charging, external)` after
registration and notifications. At the original critical branch, the latter
two valid states read false. Code signatures distinguish those observations
from other processes using the same low virtual addresses. An invalid gauge
fixture retained the last published status. QEMU clean reboot left the data
clean bit set. An earlier test stopped at an unmodeled THS read; the subsequent
clock guard and explicitly disabled fixture fixed that diagnostic path.

All 30 CTests, 441 Python tests and the repository audit pass. The freestanding
phone module fits the reserved input slot. QEMU logs are under
`work/native-touch-gate0-20260929-001/qemu-native-battery-publish-4/`,
`qemu-native-battery-consumer-5/` and `qemu-native-battery-notifications-6/`;
`work/native-battery-power-20260930-001/consumer-validation.json` contains
only observations from the verified original instructions.


## Physical power observations, 30 September 2026

Two bounded phone runs published real AXP803 data through the original source.
Run 10 lasted five minutes; run 11 lasted about 216 seconds including recovery.
Run 11 logged roughly once per second and delivered two diagnostic Power
presses through the existing HID path. UART records the resulting backlight
wake, software frame activity, fade and blank. These automated wake trials
are not a human visual check of a gesture or animation.

The denser run's groups use full PWM level 500 for the bright states, exclude
startup before 40 seconds and the shutdown wake, and require at least 15
seconds after blank for idle. The event boundaries are located between
adjacent battery samples. Positive battery current means charging; negative
current means the battery supplies part of the system load.

| Phone state | Samples | Net battery current, median (range) | Net battery power, median |
| --- | ---: | ---: | ---: |
| Initial bright lockscreen, 40.8–57.6 s | 13 | −55 mA (−59 to −40) | −207 mW |
| Two full-brightness wake intervals, 95.1–163.9 s | 12 | +29.5 mA (+26 to +105) | +111 mW |
| Dimmed idle intervals, 80.1–193.4 s | 64 | +166 mA (+78 to +169) | +630 mW |

Run 10 agrees on the direction: its initial bright lockscreen median was
−58 mA and its later blank-idle median was +168 mA. Capacity rose from 37%
to 38% in run 10 and remained 38% in run 11. Voltage was about 3.76–3.80 V.
External power remained present and usable. `REG35=18` gives the stored
500 mA input limit; `REG30=01` was also unchanged in the sampled records.
At nominal 5 V that limit corresponds to a 2.5 W ceiling, not measured input
power. VBUS voltage, actual USB current and converter losses were not measured.
Battery-side net power cannot isolate CPU power from display, graphics and
other load.

Laptop USB sustained dimmed idle and the two short wake animations in these
runs. It did not cover all load during the first bright lockscreen interval.
Continuous heavier UI use is therefore not established as sustainable. The
lower charging margin during wake is a measured load difference, not a CPU
utilization or CPU-watt estimate.

Every native temperature field was unavailable. The read-only clock/reset,
enable, calibration and data checks yielded no valid THS sample; the logs do
not identify which individual guard prevented it. Jumpdrive Linux measured
roughly 36–38 °C before/after run 10, but those recovery measurements do not
answer idle-versus-animation temperature under XNU. Enabling THS would require
configuration writes and was outside the requested read-only experiment.

The production candidate removes diagnostic Power pulses and returns to the
normal four-second log cadence. It is 26,528 bytes within the 27,648-byte
input slot. Its exact QEMU run 10 attached the framebuffer at 25.05 seconds,
accepted the UART token at 35.07 seconds and reached `MACH Reboot` at 43.09
seconds with the clean data bit. Two preceding QEMU runs reset before
framebuffer attachment, leaving their disposable data copies unclean; their
reset cause remains unresolved. They are retained as a startup-stability
limitation, not counted as successful clean reboots.

The compact [validation record](../validation/pinephone-native-battery-power-2026-09-30.json)
contains the real sample groups, verified original-consumer observations,
production hashes and post-run integrity checks. Full private UART and
recovery images are under `work/native-touch-gate0-20260929-001/`; measurement
summaries are under `work/native-battery-power-20260930-001/`.

The public builder accepts `--native-battery` only for the phone RSB profile;
the QEMU-only input profile has no physical RSB mapping. Original-userspace
QEMU validation loads the exact phone candidate and explicitly initializes
the synthetic RSB controller in its test harness.


The final production phone run published battery state at about 6 seconds,
attached the framebuffer at 37.1 seconds and enabled the touch client at 57.1
seconds. The UART token at 90.2 seconds reached `MACH Reboot` at 95.6 seconds
and Jumpdrive at 109.6 seconds. There were zero diagnostic wake pulses,
panics, queue-full messages or failed requests. The full 512 MiB post-run
data copy matches its UART hash, has clean attributes `0x80000100` and passes
read-only fsck with exit 0. The root retains SHA-256
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The final preference extraction still has `SBAutoLockTime=-1` and
`SBAutoDimTime=-1`. Recovery reports 38%, 3.774 V and Charging.

The installed normal kernel SHA-256 is
`436f536041acc76960117974d848f738abc041d64dc806a0cc65da6a8e827292`;
its timer SHA-256 is
`5f8782f07c60f601b94857f951576bcf9d1c9e437e2d33f789ebf1aeb62b0e97`.
Older rollback folders were copied and hash-verified on the host only after
the successful full integrity checks. The live normal build and the current
and last-good rollback folders remain on AHVBOOT. The phone ends in
Jumpdrive with the one-shot selector reset to `D`.

## Owner-requested laptop charging trial, 1 October 2026

The same laptop connection supplies USB power, but the stored 500 mA input
limit did not cover a full-brightness Camera preview. Camera trial 15 read
500 mA during XNU despite a 900 mA recovery setting before boot, and measured
approximately 385–386 mA net battery discharge during preview. USB presence
and a usable input do not establish that the battery is gaining charge.

The owner requested more charging current from this laptop. Two bounded
Jumpdrive trials raised the limit from 500 to 900 mA on that attachment,
checked USB online, health and charging status, and measured the battery-side
current. The first restored 500 mA after the comparison. The second retained
900 mA for recovery charging: six two-second samples measured
451–456 mA net charging, compared with 24 mA immediately before the change;
USB stayed online with health `Good`. This establishes a useful short trial
on this port, not negotiated USB capability or long-term thermal acceptance.
A 900 mA input limit is 1.8 times the former ceiling; these are input-limit
settings, not measured USB power or a general charge-rate multiplier.

The original portable [USB field transaction](../platform/native/pinephone-xnu-input/usb_input.c)
is an explicit opt-in experiment, independent of the read-only battery
sampler. The caller supplies a separately reviewed source budget. Its
prerequisites include present, usable VBUS, a valid installed battery and an
initial 500 mA limit. It changes only `REG35[7:4]` to 900 mA and temporarily
clears `REG2C[0]`, preserving other bits. Linux v6.12's
[USB power driver](https://github.com/torvalds/linux/blob/v6.12/drivers/power/supply/axp20x_usb_power.c)
identifies these fields and suspends BC detection before setting the limit,
because detection completion can overwrite that limit.

Every field write has a readback. Source loss, a changed setting or a
transfer failure initiates restoration and does not automatically raise the
limit again. Restoration verifies the conservative current first, then
restores the original BC-enable bit. A failed restoration retains a retry
state. The private Camera integration monitors on its work loop every two
seconds and restores before BSD shutdown. Its 900 mA budget is reviewed for
this trial's same laptop attachment; it is not automatic port classification.
CPU clocks, CPU rail voltage, charge voltage and charge-current registers
remain unchanged.

All 46 C tests and 466 Python tests pass. Fault tests cover each apply read,
both writes, writes that take effect despite a reported failure, preserved
unrelated bits, source loss and restoration retries. The actual compiled ARM
module also passes synthetic callback tests, including unplug restoration,
no automatic reapplication and overlap-safe memory movement. The exact
profile passes isolated QEMU clean reboot, data-only write containment,
read-only fsck and unchanged input images. QEMU has no analog charging model.
Physical Camera trial 16 applies the guard successfully and reads back
`REG35=28`, or 900 mA. Eleven steady Camera samples, after ten seconds of
settling and before the first still, measure **87–109 mA net charging,
median 101 mA**, at 3.769–3.774 V. Capacity remains 33% in those samples;
these currents do not establish a calibrated percentage-per-hour rate.
The Camera-closed portion has median 354 mA net charging, with startup and
display activity contributing to its wider range. No monitor error is
observed. Native temperature is unavailable, so long-term thermal acceptance
remains open.

The owner tests preview, saved photo and resumed preview, and reports stable
behavior. Native shutdown verifies restoration (`was_active=1`, `active=0`,
error 0) before Mach reboot; Jumpdrive independently reads back 500 mA,
health `Good`, 33% and net charging at 23 mA. The 900 mA setting is reapplied
when this M68 profile next boots with the reviewed source and prerequisites;
recovery uses the restored limit and BC detection. The full 512 MiB data copy
matches the phone, keeps clean attributes `0x80000100` and passes fsck 0.
All nine protected regions match; seven valid stock JPEGs are retained and
all six preexisting photo hashes are identical. Host mounts and UART work
are released for the owner to unplug.
[Trial contract](../specs/guest/axp803-usb-input-trial.json) and
[compact evidence](../validation/pinephone-usb-input-trial-2026-10-01.json).

## 7E18 battery discovery correction

The owner reports no battery indicator or charging state on 3.1.3. UART
confirms `PinePhoneBattery: not registry member at registerService()` even
though native PMIC measurements are valid. Exact-build inspection shows that
7E18's IOPMPowerSource factory initializes an object without attaching it;
the base IOService `start()` succeeds without creating that relationship.
UIKit's stock battery monitoring matches `IOPMPowerSource` in the service
plane and reads its properties after interest notifications.

The native adapter now calls exact-hash/prefix-guarded `attach(provider)`
before start and registration on 7E18. Failed attach releases the object;
failed start detaches and releases it, allowing a later retry. Properties are
set and status updated before first publication. The 4A102 sequence retains
its existing ABI. An original C fixture executes these failure and update
paths; binding tests reject missing or stale attach/detach records.
The corrected enlarged-RAM QEMU candidate registers PinePhoneBattery below
AppleM68Buttons and reports capacity 37 with charging set. That validates
stock registry discovery. On 6 October the independent battery-only profile
also passes the real-phone gate on the old memory layout: the owner confirms
the lock/home battery icon, charging indicator and complete Power-slider
poweroff. Continuous UART records registry publication, actual PMIC readings
at 68%, charging, native drain 0 and the AXP803 poweroff request. The separate
full read-only recovery preserves all 14 protected regions and clean data;
automount resumes. Production promotion and a deliberate unplug/replug
transition test remain separate from this accepted icon check.
See [Chapter 116](116-owner-feedback-and-profile-recovery.md).
