# 7E18 sensors and vibration: original protocols and stock endpoints

Research checkpoint: 6 October 2026. This draft covers AHV-038, AHV-039 and
AHV-040. **No sensor provider is installed, and complete physical sensor or
stock rotation acceptance remains pending.** The parent reports real MPU
identity and one raw gravity sample; six-position mapping is unvalidated.
The parallel work has no phone, UART, raw-LUN,
staging, root/data-volume or automount access. USB and shutdown work remains
with the main agent.

## PinePhone hardware map

The pinned upstream [PinePhone DTS](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi)
and [A64 DTS](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)
establish this board interface. They describe fitted-device candidates; this
research pass did not read the owner's chip IDs or establish board revision.

| Function | Part/interface | Wiring and supply |
| --- | --- | --- |
| Acceleration/gyro | MPU6050-compatible, address `0x68` | TWI1, PH2/PH3; interrupt PH5, rising; DLDO1 supplies |
| Ambient light/proximity | STK3311-compatible, address `0x48` | Same TWI1; interrupt PB0, falling |
| Vibration | GPIO-controlled motor | PD2, active high; DCDC1 supply |

TWI1 is the A64 controller at `0x01c2b000`, with GIC SPI 7. It is separate
from touch's TWI0 at `0x01c2ac00`. The pinned PinePhone DTS maps MPU axes to
board axes with rows `(0,-1,0)`, `(1,0,0)`, `(0,0,1)`. The later stock Apple
coordinate mapping still needs physical six-position validation. The camera
orientation correction is not evidence for accelerometer axis signs.

The pinned [A64 pin controller](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/pinctrl/sunxi/pinctrl-sun50i-a64.c)
selects function 2 for PH2/PH3 (SCK/SDA). The common
[pin-register definitions](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/pinctrl/sunxi/pinctrl-sunxi.h)
give a `0x24` bank stride and four-bit mux fields, so bank H's first mux
register is PIO `+0xfc`; PH2/PH3 occupy bits 8–15. PIO is `0x01c20800`.
The manufacturer [A64 User Manual v1.1](https://wiki.friendlyelec.com/wiki/images/b/b4/Allwinner_A64_User_Manual_V1.1.pdf),
section 3.21.2.55, printed page 401 (PDF page index 400), explicitly lists
PH2/PH3 function 0 as input, 1 as output, 2 as TWI1 SCK/SDA, 6 as
PH_EINT2/3, and 7 as **IO Disable**. Functions 3–5 and each nibble's high bit
are reserved. Mux 7 is therefore a disabled pin, not an IRQ. The pinned
Linux header independently defines old-layout disabled as 7 and IRQ as 6;
the A64-specific table agrees with IRQ 6 and TWI1 2.
The [A64 clock controller](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)
puts TWI1 gate/reset at CCU `+0x06c`/`+0x2d8`, bit 1. APB2 source/divider
fields are at `+0x058`. The original backend requires existing 24 MHz APB2;
it reads these fields and fails if they differ. It never changes APB2.

The pinned [Allwinner-compatible transaction definitions](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/i2c/busses/i2c-mv64xxx.c)
confirm status transitions, write-one-to-clear IFLG and the 100 ns delay
before reading a newly signaled status. The transport is original code,
with a 5 ms transaction deadline and a separate 5 ms STOP cleanup deadline.

The [MPU register header](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/iio/imu/inv_mpu6050/inv_mpu_iio.h)
and [driver's hardware table](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/iio/imu/inv_mpu6050/inv_mpu_core.c)
confirm WHO_AM_I `0x75`/value `0x68`, acceleration bytes beginning at `0x3b`,
power fields `0x6b`/`0x6c`, range bits in `0x1c`, data-ready bit 0 at `0x3a`,
and a 20 ms acceleration startup interval. WHO_AM_I `0x68` also occurs on
other reviewed MPU variants; identity alone does not prove an exact die.

The [STK register source](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/iio/light/stk3310.c)
confirms chip ID at `0x3e`, channel enable bits at `0x00`, gain/integration
fields at `0x01`/`0x02`, and big-endian proximity/light counts at `0x11`/
`0x13`. It accepts several silicon IDs including STK3335 `0x51`; do not infer
the owner's fitted chip from the DTS compatible string. Counts require
configuration-aware calibration before publishing lux or a proximity policy.

The [upstream GPIO vibrator](https://github.com/torvalds/linux/blob/f49a343b305c0b6c19a3b50c0bbf10bcd0e2e8fd/drivers/input/misc/gpio-vibra.c)
corroborates enable/disable semantics. No GPL driver code was copied into
the original protocol implementation. No PMIC or CPU-clock setting changes
are included.

## Exact 7E18 stock consumers

Private local firmware inspection uses original kernel Mach-O SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
The prelink metadata and Ghidra inspection identify:

| Bundle | Version | Relevant class/match |
| --- | --- | --- |
| `com.apple.driver.AppleEmbeddedAccelerometer` | `1.0.0d1` | `AppleLIS302DL` / `accelerometer,lis302dl`; also `AppleLIS331DLH` |
| `com.apple.driver.AppleEmbeddedLightSensor` | `1.0.0d1` | `AppleTSL2561`, `AppleTSL2581`, `AppleISL29003`, all on `AppleARMIICDevice` |
| `com.apple.iokit.IOHIDFamily` | `1.6.0` | `IOHIDEventService`, stock `IOHIDEventServiceUserClient` |

The original M68 7E18 device tree selects **TSL2561** for ALS and places
proximity calibration under multitouch. Restoring the historical ISL29003
node would select a different stock sensor. [The earlier HID startup
experiment](../57-native-hid-startup-and-sensor.md) also demonstrates why a
published sensor must not enter unsupported Samsung IIC transactions.

Stock `SBAccelerometerInterface` matches HID `PrimaryUsagePage=0xff00` and
`PrimaryUsage=3`, then uses `IOHIDServiceSetProperty` with `ReportInterval`
in microseconds. Its original kernel class clamps a nonzero interval to at
least 10,000 us. UIKit's `UIAccelerometer` negotiates raw sampling with
SpringBoardServices; SpringBoard forwards orientation/acceleration through
its existing GraphicsServices route. No replacement orientation daemon or
Apple userland text change is needed in the proposed route.

The actual `AppleLIS302DL` object vtable is `0xc032ca04`, distinct from its
metaclass table. Verified hardware methods are start at slot `0x34c`,
initialize `0x3e0`, enable `0x3e4`, and sample `0x3e8`. Its original poller
dispatches through slot `0x3bc` to `0xc030d8b5`: timestamp, signed 16.16-g
X/Y/Z, acceleration type and options. The original event factory sets event
type 13. The Apple tree's original orientation flags are 1; that value is
not a calibrated PinePhone transform.

The actual `IOHIDEventService` instance table is `0xc0312460`;
`0xc0312458` is its preceding ABI header. The actual generic `IOService`
table is `0xc01f9bd0`. Stock HID start obtains the upstream provider's
workloop, creates its own HID timers, then publishes the service. The
candidate therefore supplies a plain `IOService` parent with an original
per-instance `getWorkLoop` callback; it does not claim to be Apple IIC.

The original LIS hardware-start path allocates a command gate, timer and
software interrupt source. ReportInterval property changes enter that
interrupt path, and legacy Shake properties enter LIS/IIC operations.
Overriding only initialization/enable/sample would leave those operations
reachable. The candidate instead replaces the full hardware-start,
property/interval, open/last-close, power, interrupt, timer and shutdown
boundaries. Stock HID user-client bookkeeping and event dispatch remain
qualified calls to the exact guarded originals. Shake is unsupported.

ALS dispatch is the stock IOHID function `0xc030d875`, at slot `0x3c4`; its
event factory sets type 12 and carries a lux value plus the two sensor
channels. A single STK raw channel cannot be substituted for an Apple
two-channel spectral model without a documented conversion/calibration.

The 5 October independent static pass locates the TSL2561 report helper at
`0xc055ff4c`, hardware start at `0xc05603b4` and timestamped dispatch wrapper
at `0xc055f5f0`. Ghidra plus exact ARM disassembly confirms the wrapper calls
stock uptime and forwards timestamp low/high, lux, D1, D2 and options zero to
slot `0x3c4`. The report helper suppresses unchanged lux. Hardware start
consumes the provider's interrupt-status function and curve properties
`calibration`, `numCurves`, `ratioLimits`, `slopes` and `intercepts`.
These TSL curve inputs are not STK calibration. STK proximity counts are not
a second spectral ALS channel. No new ALS/proximity provider is published.

The FigVibrator names found in the Celestial analysis copy also occur in its
shared LINKEDIT symbol/string data; that alone does not locate an executable
implementation or establish a kernel completion ABI. This research pass
therefore leaves the downstream vibration endpoint explicitly unresolved.

Vibration starts in SpringBoard's `AVController` calls
`setVibrationPattern:` / `setVibrationEnabled:`. Exact Celestial inspection
shows these set `kFigPlayerProperty_Vibrator` on the stock FigPlayer.
`FigVibrator` and CoreTelephony vibrator names also occur in the owned cache.
The downstream kernel/CommCenter callback and its completion contract remain
unresolved; this draft does not claim a new HID vibrator would satisfy it.

## Delivered code and remaining boundaries

[Original TWI1 backend](../../platform/native/pinephone-xnu-sensors/a64_twi1.c)
owns only the TWI1 clock/reset bits, PH2/PH3 mux fields, controller clock and
bus/interrupt-control fields. It preserves unrelated bits, including touch's
PH0/PH1/TWI0 fields. It accepts only exact input/TWI1/disabled functions
0/2/7 on PH2 and PH3, rejecting output, IRQ and reserved nibble bits.
It rejects a non-idle or interrupt-enabled controller and checks both lines
high before taking ownership. Transactions and field RMW/restore
run inside injected serialization; the native adapter masks CPU0 IRQs only
for these bounded operations. This also prevents concurrent PMIC CCU/PIO
RMW from losing unrelated fields. It does not manipulate a PMIC supply.

Register reads use a repeated START and final-byte NACK, with at most 16
bytes and atomic output. Every transfer checks that owned fields still
match. Writes claim cleanup before a potentially ambiguous bus result.
STOP is attempted only for a transaction the backend started. A failed
STOP or restore leaves explicit ownership for retry; dependent clocks and
pins remain owned until the controller can be restored. There is no
unbounded wait, manual bus pulsing, or silent controller reset recovery.

[Shared MPU protocol](../../platform/native/pinephone-xnu-sensors/mpu6050.c)
checks identity, samples an atomic six-byte acceleration burst after a valid
startup interval/data-ready flag, and returns signed 16.16 g. Startup timing
begins after the wake/configuration bus writes complete; sampling timestamps
come from the injected counter after the burst. A serialized session owns
only sleep/cycle, acceleration standby and range fields. It
preserves other bits, rejects self-test/reset or conflicting configuration,
claims rollback before an ambiguous write, and retains failed restore bits
for explicit retry. Mapping accepts only a signed axis permutation.

[Original acceleration lifecycle](../../platform/native/pinephone-xnu-sensors/accel_lifecycle.c)
probes the existing supply without waking the MPU until enabled. It enforces
the 20 ms sample startup and the stock 10,000 us minimum ReportInterval.
A not-yet-ready sample rearms without fabricating data. Interval zero,
last client close, power state zero, sample failure and shutdown cancel
polling and restore owned MPU fields. Cancellation and restore failures
retain their pending ownership; shutdown blocks all new samples and enables.

[Standalone native adapter](../../platform/native/pinephone-xnu-sensors/sensor_native.c)
checks code-prefix CRCs and complete instance-table CRCs before calling
kernel functions or mapping MMIO. Its private generated header is derived
only after full original-kernel SHA-256 and method-pointer checks. It copies
the new LIS and parent instance tables into original module storage and
changes only those instances' pointers. Apple text and shared tables remain
unchanged. Command-gate actions and timer callbacks use the same workloop
gate so a queued callback cannot race restoration. Real acceleration is
converted to stock type-13 events with stock monotonic timestamps.

Prepare performs the real ID probe and creates an unpublished service.
Publish is compiled to return unsupported, regardless of probe success.
The unpublished dispose and shutdown paths retain objects/leases on failed
cleanup. Published-service attachment/start/termination rollback and boot/
final-halt invocation are reserved for the main agent's integration; the
stock candidate has not been executed. MMIO mappings remain caller-owned for the
boot. Partial failed stock initialization is retained rather than passed to
a stock free routine that expects missing expansion data.

[Shared STK reader](../../platform/native/pinephone-xnu-sensors/stk33xx.c)
returns raw counts, enabled-channel validity and gain/integration metadata.
It checks configuration across the sample and leaves output unchanged on
bus failure. It neither initializes the sensor nor publishes lux/near events.

[Shared vibration lifecycle](../../platform/native/pinephone-xnu-sensors/vibrator.c)
limits an original GPIO pulse to 1–1000 ms, rejects overlap or an already-high
pin, and retains off cleanup after failure. The caller must provide a
monotonic poller and verified existing supply; it is not an autonomous
hardware timeout or a native pin/supply driver.

[Separate binding table](../../specs/guest/sensor-bindings.json) and
[validator](../../applehv/sensor_bindings.py) select only exact-hash 7E18.
Fifty-two original-image prefixes, 22 LIS method words and three generic parent
method words were verified locally. Stock runtime CRC guards cover immutable
code/table prefixes and both complete copied tables. Exact live metaclass
identities are separate from these CRCs. Unknown kernels and 4A102 have no sensor fallback.
`native_provider_ready` is deliberately false, and provider requests fail
with the explicit missing boundaries:

1. Main-agent review and boot/final-halt integration of the standalone TWI1/
   stock HID candidate, including published-service start/termination cleanup.
2. Real MPU identity, physical six-position calibration and stock rotation.
3. Fitted STK identity, configuration/calibrated lux and proximity hysteresis.
4. FigVibrator's downstream native callback and PD2 ownership/cancellation.

Do not enable a service merely because the callback addresses are known.
Publishing stock personalities without their dependencies can stall HID
startup. Failed/absent probes must complete promptly without affecting touch.

## Stock publication, cadence and lifetime prerequisites

This section is static inspection of the exact original 7E18 kernel and the
original sensor candidate. It is a follow-up plan, not permission to enable
`native_provider_ready`, and changes no source, timing or clock guard.

The parent-supplied Jumpdrive/Linux register snapshot is CCU `+0x058 =
0x01000000`, `+0x06c = 0x00030001`, `+0x2d8 = 0x000b0007`, and PH CFG0
at physical `0x01c208fc = 0x71672222`. This decodes PH0/1/2/3 as mux 2,
PH4 as 7, PH5 as 6, PH6 as 1, and PH7 as 7. TWI1 gate bit 1 is clear;
reset-deassert bit 1 is set. The PH2/PH3 pair and APB2 source satisfy the
candidate's static ownership choices in that Linux snapshot. These are not
guest measurements and prove no MPU identity/sample. The later physical
mux diagnosis below localizes the guest `-4` independently.

The exact stock path to retain is `IOHIDEventService` initialization/start and
its stock user client, with original hooks replacing LIS hardware access:

| Boundary | Exact 7E18 evidence and required condition |
| --- | --- |
| Initialization | Qualified HID init at `0xc03093f8` allocates 0x38 bytes of expansion data at instance `+0x6c`, a lock at `+0x60`, and client bookkeeping. A successful return and complete expansion/lock state must precede stock start/free; partial init remains owned for explicit cleanup. |
| Workloop | Stock HID start at `0xc0308d94` calls hardware-start, obtains the parent's workloop through slot `0x1dc`, retains it, and creates two internal HID timers. The separate sensor gate/timer must be added to that same live workloop before hardware-start returns true. |
| Matching | Stock getters at `0xc032a8c8/0xc032a8d0/0xc032a8d8` return usage page `0xff00`, usage 3 and the interval at `+0x94`. Start writes matching properties and `DeviceUsagePairs`, then calls `registerService(2)`. `IOUserClientClass=IOHIDEventServiceUserClient` must be present before that call. |
| Registry publication | `IOService::registerService` at `0xc017e0f8` checks the IOService-plane chain reaches the registry root, otherwise logs "not registry member" and returns. Successful attach/start alone is not acceptance; verify the stock client actually opens the published accelerometer. |
| Power management | Stock LIS hardware-start at `0xc032b3d0` calls PMinit (slot `0x298`, `0xc01861f1`), parent joinPMtree (slot `0x2a0`, `0xc0184e6d`) and registerPowerDriver for two states (slot `0x2a4`, `0xc0184e8d`). The current replacement skips these calls; its setPowerState hook does not establish a registered PM lifecycle by itself. |
| Axis/event output | Stock sample-and-dispatch at `0xc032b108` applies orientation bit 8 as X/Y swap and bits 1/2/4 as X/Y/Z negation, obtains stock uptime, then dispatches through slot `0x3bc`. The candidate must use a physically measured board mapping and bit-1 X negation exactly once, with real signed 16.16-g data. Calibration remains pending; no event is emitted on a failed/not-ready read. |

Before publication, review and guard the additional PM lifecycle calls and
state-table ABI; create original two-state data with verified meanings, retain
its ownership, and validate actual on/off callbacks. Preserve the ordinary
HID init/start/free path and stock matching identity. All new bus ownership,
class construction, gate/timer creation and attach failures must leave the
service unpublished and return their real errors. The standalone raw diagnostic
must already be closed with both pending masks zero before stock prepare begins.

`ReportInterval` is microseconds. The stock interval routine at `0xc032a8e0`
clamps nonzero values below 10,000 to 10,000, cancels the timer for zero and
updates the property. Stock timer callback `0xc032b1d8` measures the sample/
dispatch work with `mach_absolute_time`, subtracts the timestamp-read overhead,
converts to microseconds, and rearms with the interval minus that work time.
If work consumes the whole interval, its next delay is 10 microseconds.
The current original lifecycle instead rearms a full interval after the work;
its effective cadence is interval plus service time. This difference is verified
statically and does not justify changing clocks or timing before physical samples.

The next cadence step is to record requested interval, wake time, burst-complete
time, dispatch time and next deadline from the stock clock, alongside valid
sample counts. Use that evidence to implement bounded interval compensation
without overlapping transfers or producing catch-up samples. Keep the 20 ms
MPU startup gate, data-ready/configuration checks and immediate stop on hard
bus/ownership failure. A first controlled cadence test can use 100,000 us,
then observe the interval requested by the real stock client; do not invent a
different interval or increase CPU frequency to conceal a slow sample path.

The lifetime contract needs explicit publication/closing/terminal phases:

1. Hold the creator's provider, upstream, workloop, gate and timer references
   while published, open to a client, or reachable by a callback. `IOEventSource`
   init at `0xc0189b1e` stores the owner pointer at `+0xc` without retaining it;
   retaining a timer alone therefore does not keep its owner alive.
2. Serialize interval, enable, last-close, sample and shutdown state through
   the same workloop gate. Set closing before accepting another client action,
   disable sampling, cancel the timer, then restore MPU fields and the owned
   TWI fields. Cache every cleanup failure; a successful cancellation cannot
   erase a failed sensor/controller restore.
3. `IOTimerEventSource::cancelTimeout` (`0xc018bb5c`) increments its generation,
   cancels the thread call and clears its deadline; it is not a callback join.
   The stock `timeoutAndRelease` at `0xc018bf04` takes the workloop gate and
   checks that generation before invoking the owner, then releases timer and
   workloop references. The immutable timer vtable at `0xc01fb66c` binds slot
   `0x7c` to generation setup `0xc018bbd9`, `0x80` to init `0xc018b9f3`,
   `0x8c` to setTimeoutUS `0xc018ba79`, `0xb0` to wakeAtTime(UnsignedWide)
   `0xc018bf61`, and `0xb4` to cancel `0xc018bb5d`. The wake path retains
   timer/workloop, records and increments its generation, and passes that token
   to the delayed callback. Prove this exact
   factory/cancel/removal path and a gate
   barrier before dropping the final provider reference; cancel alone is not
   a lifecycle acceptance result.
4. Close/detach stock user clients and finish service termination/stop before
   removing its remaining event sources or releasing the parent. The current
   dispose intentionally refuses published/attached services, and its publish
   failure branch lacks a complete PM/client/termination rollback. It must stay
   disabled until that boundary is implemented and exercised. Never release an
   object merely because asynchronous termination was requested.
5. Perform PMstop (slot `0x29c`, `0xc0185445`) outside the sensor workloop gate:
   its stock path may wait for a PM thread call, whose setPowerState callback
   needs that gate. Guard and verify the PM acknowledgement/error contract;
   do not treat arbitrary sensor errors as a valid PM acknowledgement.
6. The final original shutdown path must require the cached cleanup result and
   zero pending ownership before halt. Stock hardware-stop/system-shutdown
   callbacks have void signatures, so their invocation cannot convey success
   by itself. Keep objects, pin/clock leases and callback storage alive on any
   incomplete cleanup; retry explicitly without enabling new samples.

The first publication acceptance is a real stock user-client open, a logged
nonzero ReportInterval and valid events that rotate stock Photos after six-face
calibration, with touch working. The first lifetime acceptance is last close /
interval zero / power-off stopping events, then successful repeat open and
reboot or halt with all cleanup masks zero. Repeat open/close and failed-start
trials must show balanced references and no late callback into disposed storage.
Existing synthetic lifecycle tests do not prove those stock asynchronous paths.

## Unpublished MPU diagnostic integration

The [original diagnostic core](../../platform/native/pinephone-xnu-sensors/mpu_diagnostic.c)
and [native entry](../../platform/native/pinephone-xnu-sensors/sensor_diagnostic_native.c)
form an alternative standalone module. The builder selects it explicitly with
`component='diagnostic'`; it excludes stock service creation, global kext
loading, HID publication and timers. It must not run alongside stock sensor
prepare. All code remains original, and no Apple text or signing check changes.

Mode `0` is read-only to MPU configuration. TWI1 setup still temporarily
owns the documented controller/CCU/PIO fields. A verified sleeping/cycling or
acceleration-standby sensor is reported with flags and sample `NOT_READY`;
the mode never wakes it. Awake self-test/reset or a non-2g configuration is
rejected for acceleration. Mode `1`, explicitly authorized by the main agent,
uses the existing reversible MPU wake/range lifecycle. Both modes require
existing board supplies and reject absent/unknown identity. There is no PMIC
write. A successful open proves identity and setup, not a usable sample.

The parent first selects the full original 7E18 hash; private generation
verifies the exact binding prefixes/method words. Native guards run before
mapping or sensor access, using only two immutable main-kernel code prefixes
(`uptime`, `dynamic_cast`). The diagnostic makes no Apple calls and neither
reads nor requires kext tables, metaclass pointers or constructed class objects.
Calls require CPU0 and IRQs enabled, preserve the
caller IRQ mask and serialize each bounded CCU/PIO/TWI transaction. Two 4KiB
Device mappings, at `0x01c20000` and `0x01c2b000`, remain caller-owned for the
boot. One diagnostic session is allowed per boot.

The exported AAPCS ABI is declared in
[sensor_diagnostic_native.h](../../platform/native/pinephone-xnu-sensors/sensor_diagnostic_native.h):

| Entry | Arguments/result |
| --- | --- |
| `ahv_sensor_diag_open` | Map-IO callback, Device-map callback, logger, `uint32_t mode`; returns the actual initialization error, separate from cleanup status. |
| `ahv_sensor_diag_probe` | `AhvMpu6050Snapshot *`: four bytes, identity/power1/power2/accel configuration; unchanged on failure. |
| `ahv_sensor_diag_sample` | `AhvAcceleration *`: 24 bytes, signed 16.16-g X/Y/Z at offsets 0/4/8, 24MHz counter ticks at offset 16; raw sensor axes, unchanged on failure. |
| `ahv_sensor_diag_report` | ABI-v1 72-byte report with mode/phase/flags, sample count, operation/cleanup errors, pending MPU/TWI masks and last bus stage/status; cached successful snapshot plus saved/expected owned MPU fields. No hardware access. |
| `ahv_sensor_diag_cleanup` | No arguments; one final bounded result. Zero means sampling is stopped and all claimed MPU/TWI state is restored; nonzero must block final halt. Explicit retry retains failed ownership. |

The snapshot and its flags refer to the last successful probe. On temporary
wake open, that first snapshot records the prior configuration; a later probe
reports the awake configuration. Probe/sample return actual values only on
success. `NOT_READY` is normal during the 20ms startup interval. A hard probe/
sample error closes further sampling while retaining the original operation
error; cleanup reports its own error separately. Neither a cached ID nor a
successful rollback turns a failed operation into success.

Cleanup closes entry before claiming serialization. A busy callback causes a
prompt error and blocks halt; later cleanup can retry. If a failed transfer
left STOP pending, the new bounded `ahv_twi1_quiesce` retries only our STOP and
checks owned prerequisites, clock, controller and high lines without releasing
leases. Cleanup then restores MPU fields with readback, followed by TWI fields.
It never resets/pulses the bus or overwrites another owner's configuration.
An error at any stage keeps the necessary clocks/pins and dirty state.

Concrete parent integration requirements:

1. Select the diagnostic sources once under an explicit profile flag and the
   exact hash. The current input runtime already has camera memory helpers;
   do not merge duplicate strong `__aeabi_memcpy4/8` definitions or suppress
   linker errors. The standalone object includes its own original helpers.
2. Invoke open from original AHV code after map callbacks are available, in
   CPU0/IRQ-enabled context. `ahv_native_button_ready` is a possible reviewed
   startup point; `button_poll` can sample at a low explicit rate such as 1Hz.
   There is no installed hook or automatic poller in this candidate.
3. Stop scheduling diagnostics and call cleanup from the pre-unmount
   `ahv_native_power_shutdown` path, before `native_power_lock`, following the
   existing camera cleanup ordering. Retain a nonzero result, and require a
   successful cleanup result in `ahv_native_poweroff` before the drain/PMIC
   request. The current void shutdown entry cannot silently ignore this error.
4. Keep publication off. Capture UART before owner testing; record display
   up/down, top up/down and left edge up/down positions with the real raw
   samples and timestamps. Derive axis signs/permutation from those readings
   before the stock Photos rotation trial. M68/N45 remain unchanged.

At the native 5ms transaction timeout, conservative bus budgets are: probe
40ms, sample 80ms, one cleanup attempt 100ms, and open with both internal and
outer failed-start cleanup attempts 360ms. These exclude parent mapper/logger
execution and short MMIO bookkeeping. A single IRQ-masked transaction is at
most 5ms plus its separate 5ms STOP cleanup. Startup does not sleep/spin for
20ms; early samples return `NOT_READY` and the caller decides when to retry.

The guard-corrected diagnostic object and current footprint are recorded in
`diagnostic-candidate-002/receipt.json` and `fit-receipt.json` below. Its host-only
link uses the parent's candidate base `0xc07e8000` and checks against the earlier
11,100-byte footprint. Reserving that range and combining input/USB remain the
parent's responsibility. No illustrative link assigns or stages a hardware address.

### Constructor-safe guard audit and six positions

Ghidra and the exact original kernel establish that `OSDictionary::metaClass`
at `0xc01f40d4` points to the zero-fill `gMetaClass` object at `0xc023881c`;
`OSNumber::metaClass` at `0xc01f4400` points to `0xc0238864`. Their stock
constructors install vptrs `0xc01f40e4` and `0xc01f4410`, respectively (eight
bytes after each Itanium vtable header). The original Mach-O has no file bytes
for those class objects. A CRC of the objects would reject ordinary construction.

No runtime sensor CRC includes either pointer slot or mutable class object.
The unpublished stock adapter instead checks each pointer equals its exact
object address before dereferencing, then requires the constructed vptr to equal
the immutable meta-vtable address; it repeats that identity check after kext
loading. The immutable meta-vtable prefixes themselves remain CRC guarded.
An uninitialized or changed identity is rejected, with publication still disabled.
The raw diagnostic has no such dependency and works before kext constructors.

The parent's first physical raw-MPU trial reached open but returned mode 1,
`rc=-4`, cleanup zero, no identified MPU and no samples. Its saved UART is
`work/usb-device-7e18-20261005-001/physical3/run1/uart-live.raw`. The emitted
OPEN line excludes entry-claim rejection. Mapping failures return `-3`, so
they cannot directly explain this `-4`; counter-frequency/immutable-guard
rejection and post-map TWI ownership conflicts remain possible. Zero cleanup
and pending masks prove only that this failed attempt retained no leases.
This trial does not establish working hardware acceleration or orientation.

Candidate 003 instruments open without weakening its checks. STAGE values are
1 counter-frequency check, 2 immutable CRC guards, 3 CCU/PIO mapping, 4 TWI
mapping, and 5 core MPU open. The final stage line includes actual CNTFRQ,
TWI stage/status/control and all five saved gate/reset/pin/clock/control words.
A failed CRC prints address and actual/expected CRC. Each map logs physical
address, mapper's starting VA, Device-map return, expected next VA and error.
Logging occurs outside the transport IRQ-masked transactions.

Ghidra plus ARM/Thumb disassembly verifies `ml_io_map` at `0xc006963c` calls
`io_map` and preserves its starting VA in r0 on return. `pmap_map_bd` at
`0xc0060de4` returns the following VA after mapping the physical interval.
The caller's callbacks therefore must return start VA and start VA + 4096,
respectively. Zero/status/start-VA returns from the second callback are rejected
before MMIO. A shared original sensor-only mapping helper also rejects malformed
alignment and overflowing page intervals. It changes no mapper or Apple code.

The inspected standalone A53 timer callbacks read the same physical counter
(`mrrc p15,0,c14`) as the diagnostic. Their initialization does not alter the
CNTFRQ register (`c14,c0,0`). The strict 24 MHz gate remains in place.

### Physical mux-7 diagnosis and bounded ownership correction

The parent reports the subsequent captured run at
`work/usb-device-7e18-20261005-001/physical5/run1/uart-live.raw` measured
CNTFRQ `24000000`, passed immutable guards and both mapping callbacks, and
reached STAGE 5. Its saved gate/reset/pin/clock/control words were
`00010001/00010001/77777722/00000000/00000000`; open returned `-4`, with no
I2C transaction and cleanup zero. This is parent-provided physical evidence;
the parallel agent did not open the active capture or access the phone.

The captured PH2/PH3 fields are both 7. The old transport admitted only 0/2,
so it rejected this documented disabled state before acquiring the pins or
reading MPU identity. The source correction admits exact 7 alongside 0/2.
The existing IRQ serialization, controller interrupt/busy checks, high-line
check, lease-before-ambiguous-write handling and rollback order are unchanged.
The masked transition is `77777722` → `77772222`; successful cleanup restores
PH2/PH3 to 7 while preserving touch and any unrelated-field changes.
An ownership conflict or stuck STOP still retains the prerequisite leases
and a nonzero cleanup result. No APB/CPU-clock, PMIC, publication, power
management or report-cadence change accompanies this fix.

The expanded synthetic fixture first failed against the old transport and
then passed after the correction. It tests all 256 PH2/PH3 nibble combinations
(only the nine 0/2/7 pairs are accepted), the exact captured mux word,
unchanged busy/IRQ/manual-line rejection, every modeled startup read failure
and ambiguous write outcome, unrelated-field preservation, stuck-STOP retry
and refusal to overwrite an IRQ owner appearing behind the lease. The focused
command `python3 -m unittest tests.test_sensor_twi1 tests.test_sensor_diagnostic
tests.test_sensor_lifecycle -v` passes all four tests with direct UBSan fixtures.
The parent owns the full suite, rebuilt module and next physical trial.
At this correction checkpoint MPU identity, raw samples, six-position axes
and stock rotation were still pending physical acceptance; publication
remains disabled.

### First physical MPU sample and retryable readiness

The parent reports physical trial 4 subsequently opened and probed the MPU
successfully: CNTFRQ `24000000`, identity `68`, saved power1/power2/config
`48/3f/00`, and awake probe `08/07/00`. The first sample was signed 16.16 g
`X=888`, `Y=-2160`, `Z=57504`, at ticks `36f58b26`. The next sample returned
`-3`; final cleanup returned zero, with both ownership masks and STOP pending
zero. This is one real raw sample plus successful restoration, not a six-face
axis map or stock rotation acceptance. These are parent-provided trace facts;
the parallel agent did not access the active capture or the phone.

`-3` is `AHV_SENSOR_NOT_READY`. The diagnostic deliberately keeps its OPEN
phase and sensor active on that result. Sample readiness gates include a
closed/inactive session, read-only sleeping/standby state, the first 20 ms of
startup, and MPU INT_STATUS `0x3a` bit 0 clear. The initialized native transport
does not normally produce `-3` after successful open; its pre-initialization
path requires missing IO callbacks. After a successful sample and unchanged
session, data-ready clear is the likely next boundary. That register/value
was not captured in this trial, so this remains an inference.

Read-only inspection of `platform/native/pinephone-xnu-usb/native_trial.c`
confirms the temporary caller requests up to three samples consecutively,
with no wait between them. Its loop condition is `!sensor`; therefore any
nonzero result, including retryable `-3`, ends this temporary sampling loop
and runs cleanup. The driver itself does not treat readiness as fatal. The
parent owns any bounded wait/retry change to that caller; no cadence, power
management or publication behavior changes here.

The new private `ahv_mpu_diag_sample_traced` helper captures the last **existing**
MPU read as four 32-bit values: register, read length, first byte, read error.
Register/byte `ffffffff` means no attempted read/no valid byte, respectively.
The existing native sample export and 72-byte report ABI are unchanged. On
a nonzero sample result the native log now adds phase/active, TWI
stage/status/control, bus error/cleanup, and `reg/len/value/readrc`. A normal
data-ready-clear result should show `phase=1 active=1 reg=0000003a len=1
value=00000000 readrc=0 busrc=0`; a startup rejection has no attempted read,
while transport failure retains its actual error and an invalid-byte sentinel.
No extra bus reads, counter calls or waits are added.

Eight focused tests pass across `tests.test_sensor_diagnostic`,
`tests.test_sensor_twi1` and `tests.test_sensor_build`, including direct UBSan
fixtures and unpublished freestanding ARM cross-builds without undefined
symbols. The final additional trace-equivalence fixture passes both diagnostic
tests again: traced/plain sample and readiness paths use identical model
counter/transaction/write counts, not-ready leaves outputs and ownership
unchanged, and a later ready sample succeeds. Startup/no-read and real NACK
error paths are also distinguished. The parent owns rebuilding placement
receipts, the full suite and the next physical capture.

### Offline 100 ms raw-sample coordinator

The original [poll helper](../../platform/native/pinephone-xnu-sensors/diagnostic_poll.h)
and implementation expose private portable `ahv_diag_poll_start/tick/stop`
functions. Existing profile/build defaults do not select them; the explicit
native component below includes them. They change no existing diagnostic
export or 72-byte report ABI. The parent injects
wrappers for existing report/open/sample/cleanup, the 24 MHz counter, and
short IRQ metadata guards. Diagnostic callbacks run with IRQs enabled;
the counter callback must itself be bounded and safe inside the guard.

Start verifies an ABI-v1 EMPTY/unowned diagnostic before opening an explicit
read-only or temporary-wake session. The first attempt is 100 ms after open;
the existing MPU 20 ms startup/data-ready checks remain authoritative. Tick
attempts at most one sample per `2,400,000` ticks, keeps `-3` retryable and
leaves failure outputs unchanged. Delayed slots are skipped without catch-up
bursts; the 64-bit counter may wrap, while backward movement closes sampling.
There is no timer allocation, spin/wait, watchdog, axis transform or HID event.

Stop closes admission before cleanup. An in-flight operation returns busy,
and any cleanup/readback/report failure remains owned for explicit retry.
Zero requires CLOSED with zero MPU/TWI/STOP pending and cleanup error; the
original operation error remains separate. Parent shutdown must require this
result. The parent also owns timer scheduling/cancel/join and persistent
state/callback storage; successful cleanup alone does not join a parent timer.
Never call the diagnostic separately while the helper owns it or reset its
state to reopen the same native diagnostic during that boot.

The ARM private state is 72 bytes. An offline Cortex-A53 ARM32 soft-float
cross-build has 1,800 text bytes for the helper, no data/BSS; an isolated link
with the existing original memory helpers has 2,092 text bytes and no undefined
symbols. A combined module must include those memory helpers once. These
are build measurements, not a reserved address or hardware receipt.

Twelve focused tests pass across poll, diagnostic, TWI, lifecycle and native
build modules. Original UBSan fixtures cover cadence boundaries, frozen/wrapped/
backward counters, readiness retry, foreign-owner rejection, startup failures,
hard sample errors, invalid cleanup-success claims, retained cleanup/report
failures, and stop during startup/sample/cleanup. The integration fixture uses
the actual original diagnostic/TWI/MPU code on synthetic MMIO: six signed gravity
positions, retryable data-ready clear, stuck STOP and MPU restore failures,
then exact pin/register restoration. No physical axis calibration is inferred.

For owner testing, the parent starts UART before enabling the stream, polls
through its existing timer at least every 100 ms, records the six face labels
with native samples/timestamps, and keeps capturing through stop/recovery.
The owner can hold each face for three seconds without a timed watchdog.
The parent owns linking, full tests, placement, profile selection and staging.

After six-face calibration, the smallest remaining **stock** integration gate
is the guarded service lifecycle. Current hardware-start omits stock PMinit/
joinPMtree/registerPowerDriver, publish failure lacks complete PM/client
rollback, and dispose refuses a published service. Close that boundary with
verified PM state data, rooted registry/client open, and callback-safe stop/
cleanup before permitting stock publication; calibration alone is insufficient.
The tracked `native_provider_ready` gate remains false. The existing detailed
exact-build evidence above identifies the required calls and timer lifetime.

### Explicit native stream component and report ABI

`build_sensor_candidate(..., component='diagnostic-poll')` selects the original
portable helper and [native wrapper](../../platform/native/pinephone-xnu-sensors/sensor_poll_native.h)
alongside the unchanged raw diagnostic, TWI/MPU code and one `sensor_mem.c`.
The existing `stock-hid` and `diagnostic` defaults remain available. This new
component creates no timer, performs no automatic startup/reboot and publishes
no stock service. The parent must explicitly call start from CPU0 with IRQs
enabled, using its existing Device-map/logger callbacks. The wrapper checks
24 MHz; the diagnostic then performs the existing immutable exact-build
guards and owned hardware lifecycle. Existing raw exports remain compatible,
but raw and streamed sessions must never be opened together in one boot.

| Native export | AAPCS contract |
| --- | --- |
| `ahv_sensor_poll_start` | Same mapper/Device-map/logger types as raw open, then `uint32_t mode` (0 read-only, 1 explicit temporary wake); returns the actual error. One explicit stream selection per boot. |
| `ahv_sensor_poll_tick` | `AhvAcceleration *`, unchanged 24-byte layout. At most one 100 ms attempt; zero delivers real raw axes/timestamp, `-3` is retryable. Failures or a concurrent stop leave output unchanged. Existing diagnostic UART lines remain the capture output. |
| `ahv_sensor_poll_stop` | No arguments. Closes admission before cleanup; CPU0/IRQ-enabled bounded restore. Busy/failed cleanup blocks halt. A foreign raw diagnostic is untouched and prevents zero too. An IRQ-disabled CPU0 call closes admission but rejects cleanup; retry before the parent's final IRQ lock. |
| `ahv_sensor_poll_report` | `AhvSensorPollReport *`, 136 bytes; CPU0 cached snapshot, safe with IRQs disabled. Busy/error leaves output unchanged; no I2C or counter read. |

Report version 1 is pointer-free and has this exact byte layout:

| Byte offsets | Fields in order |
| --- | --- |
| 0, 4, 8, 12 | `abi_version=1`, `selected`, `mode`, `phase` (portable phase IDs 0–4) |
| 16, 20, 24, 28 | `attempts`, `samples`, `not_ready`, `owned` |
| 32, 36 | `busy`, `stop_requested` (includes native closing) |
| 40, 44, 48 | signed `operation_error`, `cleanup_error`, `entry_error` (native context/final-cleanliness check) |
| 52, 56 | last attempt counter low/high words |
| 60 | signed `diagnostic_report_error`, zero on a valid returned snapshot |
| 64 | unchanged 72-byte `AhvSensorDiagnosticReport`; total size 136 |

Counts describe helper attempts/valid samples; a stop can discard delivery of
an in-flight valid sample. An owned RUNNING helper whose native admission has
closed reports STOPPING. Embedded snapshot flags retain their original meaning:
the last successful probe may describe pre-wake configuration, while saved/
expected fields describe the temporary register lease. Do not infer current
sleep state from a cached pre-wake snapshot.

The parent polls this explicitly selected component from its existing input
thread-call, cancels/closes and joins that callback before final halt, then
requires a zero stop result and zero owned/pending state. It must keep the
module/state alive through any retry and avoid the temporary trial's older
three-sample raw open when selecting the stream. All installation, callback
scheduling and UART/phone access remain with the parent.

The exact original-kernel build is recorded in a new immutable private
`native-poll-candidate-*` directory under
`work/sensors-7e18-20261005-001`. Its relocatable ELF is 22,240 bytes; LLVM
reports text/rodata 15,121, data 0 and BSS 296 (allocated sum 15,417).
This exceeds the earlier 11,100-byte diagnostic budget. These values do not
assign a runtime VA or include final-link alignment; the parent must create a
new fit/placement receipt before staging and reserve/zero the BSS before entry.
The build report records exact
original-kernel/source/binding hashes, the four new plus five legacy exports
as relocatable text offsets, ABI sizes and explicit-start/no-timer/no-reboot
policy. Hardware, installation and publication remain false.

Twenty-three focused tests pass, including native CPU/IRQ/start-frequency
guards, inactive behavior, retryable reads, stop during sample, atomic outputs,
foreign-owner refusal and failed-cleanup retry using actual original diagnostic/
TWI/MPU code on synthetic MMIO. The new full component cross-build verifies all
nine exports, unchanged structures, no undefined symbols, one memory-helper
copy, counterfeit-kernel rejection and no-overwrite outputs. This is offline
test/build evidence; real continuous samples and calibrated axes remain pending.

The physical raw test order is **display up, display down, top edge up, top
edge down, left edge up, left edge down**. Hold each position still for three
seconds and capture at least two samples per position. Each opposite pair
should reverse its dominant gravity component. In MPU-native coordinates, a
positive sensor axis pointing up reads about `+65536` (one g in 16.16 units);
the negative axis pointing up reads about `-65536`, with other components near
zero. Thus the native reference is `+Z/-Z`, `+X/-X`, `+Y/-Y`. Which phone face
corresponds to those axes and signs is explicitly unvalidated; do not assign
screen/top/left signs from the device-tree matrix before measuring the real board.

## First acceptance tests, in order

### Offline finite polling trial and parent hooks

The separate original `trial_poll.c/.h` wraps the explicit native stream. It
does not create a timer or publish a sensor. The caller selects mode and a
finite limit of **1–1800 actual read attempts**, not callback invocations or
valid samples. This also bounds the existing diagnostic's data-not-ready UART
lines. A successful limit-triggered restore leaves iOS running. A hard read
error closes admission; failed/busy restoration remains owned and requires
explicit parent retry before halt. The five raw and four poll exports remain
unchanged.

The immutable private composition and linker receipts are in
`work/sensors-7e18-20261006-001/trial-review-001/`. The object is
25,020 bytes, with no undefined symbols. Its LLVM section sum is 17,090 bytes
(text/rodata 16,762; BSS 328); the final linker discards ARM unwind sections.
The actual zero-filled flat payload is **16,568 bytes**, ending at
`0xc07ec0b8`, with **16,200 bytes spare** in `0xc07e8000..0xc07f0000`.
Its SHA-256 is
`24be685340fe5b5e9d3c46fc13e63947f83ea4104eecb4d99c989b004cb4a89d`
(CRC32 `0x3a2c6618`).
These addresses belong only to that exact flat receipt; another composition
must obtain its own symbol/fit/hash receipt.

| New ARM entry | Exact AAPCS contract |
| --- | --- |
| `0xc07eb60c` `ahv_sensor_trial_start` | `int (AhvSensorMapIO, AhvSensorMapDevice, AhvSensorPrint, uint32_t mode, uint32_t attempt_limit)`; the fifth argument is on the stack. CPU0 with IRQs enabled, one explicit selection per boot. |
| `0xc07eb7c0` `ahv_sensor_trial_tick` | `int (void)`; invokes the native cadence gate and keeps the original raw UART format. `-3` is retryable and is not a fatal trial failure. No manufactured orientation or duplicate sample log. |
| `0xc07eb9ec` `ahv_sensor_trial_stop` | `int (void)`; closes admission before restoration. An in-flight adapter call returns BUSY even if its underlying restoration already completed. IRQ-disabled stop closes admission but rejects restoration; retry with IRQs enabled. |
| `0xc07eba9c` `ahv_sensor_trial_report` | `int (AhvSensorTrialReport *)`; CPU0 cached atomic 176-byte report, safe with IRQs masked. Error leaves the output untouched. A report is not callback join. |

Report version 1 has ten 32-bit fields at bytes 0–36:
`abi_version`, `selected`, `mode`, `attempt_limit`, `phase`, `limit_reached`,
`stop_requested`, `busy`, signed `operation_error` and signed `cleanup_error`.
The unchanged 136-byte native poll report begins at byte 40. A valid report
returns `busy=0`; racing report calls return BUSY without copying partial state.
The embedded diagnostic includes the actual MPU/TWI/STOP pending masks.

Only the sensor adapter and new focused fixtures changed in this step. The
following edits to shared trial/input code remain the parent's integration:

1. Extend `hardware_trial.py`'s explicit sensor-component selection to accept
   this composition and its pinned object receipt. The current builder accepts
   only `diagnostic` and exports raw open/probe/sample/cleanup; it must not
   silently install this stream under that older component. Compile the
   adapter once with the poll component and one `sensor_mem.c`, link within
   the reserved sensor slot, and generate the four trial-entry definitions
   from the actual linked symbols. Keep the accepted profiles unchanged.
2. Check the entire flat payload CRC **once before any entry mutates BSS**.
   Call start explicitly with the existing mapper/logger callbacks. Do not
   invoke the old USB trial's three immediate raw reads in the same boot.
   Begin UART capture before asking the owner to change orientations.
3. At the existing `button_poll` callback's admission boundary, use a parent
   closing flag and in-flight count under the CPU0 IRQ metadata guard. Each
   admitted callback holds its count through the final rearm decision. Invoke
   trial tick only while selected/admitted; allow `-3`, retain other errors and
   close admission on a hard error. The existing 40 ms callback schedule
   quantizes the helper's 100 ms minimum to approximately **120 ms between
   attempts**, plus service time, rather than an exact 10 Hz stream.
4. Before final shutdown, close parent admission/rearm under that same guard,
   cancel the delayed call and join all admitted work with IRQs and scheduling
   still available. Do not wait while holding the IRQ lock or inside that same
   callback. Keep both call/state and module boot-resident: a kernel worker may
   already have dequeued a callback that has not yet entered the admission
   guard; that late entry must see closing and return without sampling/rearm.
5. After admitted work acknowledges completion, require zero trial stop and
   a clean cached report: CLOSED, no busy/owned/pending/cleanup error. Busy or
   any error blocks halt and retains state for explicit bounded retry. The
   shared final halt gate must require this cached successful result as well
   as camera/USB/storage cleanup. Current trial cleanup occurs before
   `native_power_stopping` is set and does not cancel the input call; that
   ordering alone cannot establish the required stream teardown.

Exact 7E18 `_thread_call_cancel` is Thumb `0xc002afa9`; it dequeues under the
stock lock and returns whether queue membership existed. Its immutable
16-byte prefix SHA-256 is
`6b1e8ea53923320b3df6eeb1a04bf20dc2917692fbefd1a03d085b2e7c8112cc`.
`_thread_call_free` at `0xc002aa81` only checks the queue pointer at call
`+8` before freeing. Neither waits for an executing callback; no
`thread_call_cancel_wait` symbol exists in this kernel. They therefore do not
provide callback join. Guard any new direct kernel call by original hash and
prefix, retain boot-resident state, and use the parent admission/acknowledgment
boundary above. Cancellation's false return can mean already dequeued, not
proof that no callback will enter.

The new synthetic fixture composes the adapter with the actual original
poll/diagnostic/MPU/TWI code. Its eleven fresh-session cases cover finite
logging, sleeping/read-only behavior, the real 40 ms caller cadence,
stop during open/read/start logging, atomic reports, foreign-owner refusal,
IRQ guards, stuck STOP and failed MPU restore, including failure at the
attempt limit. The ARM fixture checks exported addresses, zero-filled BSS,
the 32 KiB fit and deliberate linker overflow rejection. No phone or QEMU
ran this adapter. Shared integration, continuous real samples and owner axes
acceptance remain pending; stock publication remains disabled.
The 6 October review reproduced one report defect: a stop during the startup
logger made start return BUSY while `operation_error` retained zero. The final
startup result is now cached after that admission check, and the existing
race fixture requires the report to retain BUSY through successful cleanup.
Report layout and all callable addresses remain unchanged. The old 5 October
candidate is preserved; its payload hash is not the current source's hash.

The final focused run passes **25 tests in 7.871 seconds**; the failing
regression, passing command/output and source hashes are retained in
`regression-reproduced.json` and `focused-tests-final.json` beside the new
composition receipt. The parent reports an earlier full-suite pass of 647
Python tests and 63 CTests; that run precedes this reporting fix. The parent
retains full-suite, audit, shared integration and hardware work.

### Verified stock rotation consumer and signed units

A fresh Ghidra pass over the owned 7E18 SpringBoard, UIKit, accelerometer
kext and HID kext confirms the complete consumer boundary. SpringBoard
callback `0x00042380` switches on HID type 13, reads fields `0x000d0000`,
`0x000d0001`, `0x000d0002` with `IOHIDEventGetFloatValue` and acceleration
type `0x000d0003` with the integer getter. Only acceleration type 0 enters
its orientation classifier. `SBAccelerometerInterface` forwards raw data
at `0x0009ca20`, matches usage page `0xff00`/usage 3 through `0x0004041c`,
and sets microsecond `ReportInterval` through `0x00040584`.

The stock LIS sample hook at `0xc032a1b8` converts signed sensor bytes by
1187 (approximately 18.1 mg in 16.16 units). Poller `0xc032b108` applies
the original orientation flags before the unchanged HID dispatch/factory.
The owned cache's `IOHIDEventGetFloatValue` is `0x3149622c`; its acceleration
field path ends at signed conversion `0x314961f4`, multiplying by the exact
double **1/65536** at `0x31496220`. Thus an original native dispatch value
`65536` means **+1 g**, not milligals, m/s², raw MPU counts or a float's bits.
The MPU transport returns signed 16.16-g values; its native diagnostic axes
are not yet Apple-coordinate values.

UIKit's event handler reads the GraphicsServices acceleration axes at
`0x324f9c64` and forwards them to `UIAccelerometer` at `0x326d7d64`.
Orientation events use the stock GraphicsServices route, with
`UIWindow::_handleDeviceOrientationChange:` at `0x32511790` updating the
interface when autorotation is permitted. This confirms the stock path; it
does not imply that SpringBoard's home screen itself rotates.

The exact SpringBoard classifier's dominant signed scores are `-Y`, `+Y`,
`-X`, `+X`, `-Z/2` and `+Z` for orientation IDs 1–6; the face-up score is
normalized before confidence comparison. This agrees with the documented
[UIAcceleration](https://developer.apple.com/documentation/uikit/uiacceleration)
contract, which reports approximately `(0,0,-1)` with the screen facing up.
The stock-coordinate acceptance targets below follow that classifier and
the API contract. They are **not predictions of MPU-native axes**:

| Owner position | Expected final stock vector, about one g | Stock orientation ID |
| --- | --- | --- |
| Display up | `(0,0,-65536)` | 5, face up |
| Display down | `(0,0,+65536)` | 6, face down |
| Top edge up | `(0,-65536,0)` | 1, portrait |
| Top edge down | `(0,+65536,0)` | 2, upside-down portrait |
| Left edge up | `(+65536,0,0)` | 4, landscape right |
| Left edge down | `(-65536,0,0)` | 3, landscape left |

After the raw six-position capture, derive the physical signed permutation
that gives those **post-stock-orientation** vectors. The candidate applies
the existing M68 bit-1 X negation once in its emit boundary, so its pre-emit
matrix must account for that final negation rather than applying it twice.
In particular, blindly forwarding a display-up MPU `+Z` as Apple `+Z` would
invert face up/down. The exact board/MPU transform remains unknown until the
owner capture. Even after calibration, PM registration and publication/
termination lifetime requirements above must close before enabling rotation.

| Issue | First physical acceptance |
| --- | --- |
| AHV-038 | Read the real MPU identity and six gravity positions with timestamped UART; then rotate a stock Photos image portrait → landscape → portrait through stock UIKit/SpringBoard, with touch still working. No fabricated orientation events. |
| AHV-039 | Read the fitted STK identity and configuration; show distinct raw light levels under cover/bright light. After calibration, verify stock auto-brightness and cover/uncover proximity events with bounded, reversible screen blank/wake. No call/network requirement for the first gate. |
| AHV-040 | A 100 ms original PD2 probe is felt by the owner and returns low; then a stock local vibration request reaches the native endpoint, with cancellation and shutdown leaving PD2 low. |

The main agent owns each stage → boot → capture → recovery run. UART must
already be recording before a manual acceptance request. M68/N45 remain
unchanged; no sensor staging is included in this draft.

## Verification and provenance

The original C fixtures compile directly under the Python tests with UBSan.
They exercise invalid/absent identities, every MPU start
read failure, ambiguous writes and failed-restore retry, unrelated-bit
preservation, signed/big-endian samples, unchanged failure outputs, axis-map
validation, clock wrap, STK disabled-channel validity, and bounded motor/off
retry. MPU, STK and vibrator sources cross-compile as freestanding ARMv6
soft-float objects with no undefined helper symbols. These are synthetic and
cross-build results, not QEMU or phone execution.

TWI1 fault fixtures cover every modeled start/transaction read failure,
ambiguous writes with both applied/not-applied outcomes, bounded frozen and
wrapped counters, NACK, occupied pins/bus, stuck STOP with prerequisite
retention, conflicting ownership, atomic outputs and unrelated-field
preservation. Lifecycle fixtures cover startup gating, real signed gravity
values, interval/off transitions, timer arm/cancel failure, failed MPU
restore retry, emission failure and repeatable shutdown. A synthetic ABI
header also cross-builds all original native glue without Apple inputs and
checks that the resulting object has no undefined symbols.

The foundation checkpoint passed 56 CTests and 567 Python tests, none skipped.
The follow-up full `make test` passes 57 CTests and 575 Python tests, none
skipped, outside the sandbox. The first sandboxed run passed all CTests and
sensor tests but hit 20 existing test environment failures: QEMU Unix sockets,
LeakSanitizer under ptrace and a temporary synthetic Git commit. Both complete
logs are preserved as `make-test-lifecycle-final.log` and
`make-test-lifecycle-unsandboxed.log`. No shared build file was edited.

The immutable `native-candidate-002/sensors.o` is a 22,928-byte ARM32
soft-float relocatable object, SHA-256
`0ee44ab9c60047dc17940ca8a279ada403f9a1fd7c656cb66472dab3bc4ea6ca`,
with no undefined symbols. Its receipt pins source/header, binding, original
kernel and artifact hashes; the separate `lifecycle-abi-final.json` records
the verified original-image facts. Publication, installation and hardware
execution are all false. These receipts and objects remain private.
The source-tree audit result is retained as `audit-lifecycle-final.json`.

The 5 October diagnostic follow-up passes 14 focused Python tests with direct
UBSan C fixtures and freestanding ARM builds. They cover six real-number
gravity positions in the synthetic model, strict read-only sleep behavior,
temporary wake/readback/restore, every modeled ambiguous MPU wake write,
absent identity, probe failure with atomic outputs, stuck STOP, quiesce retry,
preserved clock/pin prerequisites, ownership conflicts, later unrelated MPU
field changes, and repeated cleanup. No sensor ran in QEMU or on the phone.
The main agent owns the follow-up full regression and hardware integration.
Evidence is in `work/sensors-7e18-20261005-001/focused-tests-final.log`,
`diagnostic-candidate-001/receipt.json`, `fit-receipt.json` within that candidate,
and `als-independent-static.json`. The diagnostic audit result is retained as
`audit-diagnostic-final.json` in the same private work directory.

The constructor-safe guard follow-up passes 17 focused Python tests, none
skipped, including the existing UBSan fault fixtures and both freestanding ARM
builds. New fixtures expose only the diagnostic's two code ranges before kext
loading, simulate mutable metaclass construction/bookkeeping without CRC failure,
reject changed immutable meta-vtables, and reject alternate metaclass pointer
identities even when their synthetic prefix hash is recomputed. The observed
test command/results and source hashes are retained in
`focused-tests-runtime-guard.json`; numeric ABI evidence is in
`runtime-guard-audit.json`. The immutable corrected object is
`diagnostic-candidate-002/sensor-diagnostic.o`, 15,392 bytes, SHA-256
`a65fb3f420ffb1c9deaeb9056d04b2c468a1d85ce9bf8600f8a784369661d1de`,
with no undefined symbols. Its receipt and host-only fit evidence are separate
from candidate 001. No sensor hardware execution is claimed by these results.

The native-open instrumentation follow-up passes 18 focused tests, none skipped,
with the existing UBSan transport/cleanup fixtures and both ARM builds. The
new direct C mapping fixture checks successful callbacks, every modeled incorrect
Device-map return, zero/misaligned/overflowing VA, invalid physical bounds and
missing callbacks without subsequent Device-map/MMIO access. Its results/source
hashes are retained in `focused-tests-native-open.json`; the physical failure
and exact mapper ABI evidence are in `native-open-failure-evidence.json`.
The current standalone candidate, footprint and exported addresses are pinned
by `diagnostic-candidate-003/receipt.json`, `fit-receipt.json` and `placement.txt`.
Publication stays disabled; the parent owns recovery, further boots and full tests.

Private evidence is retained in `work/sensors-7e18-20261004-001/`; original
Apple resources and decompilation remain ignored. Extracted accelerometer,
light and HID images have SHA-256 respectively
`a83933165ad1134ba17d1aeff5b864420119fb0aad798ed29bf45bfe6976d1ef`,
`e641572e56cc94e571c0180a5b4431e420ac821a104c596f2d50b51e85a64be2`,
`60608e2528184c17d3960cc91b3985727013c0a5edb44f16ce29757343dbee36`.
Pinned MPU header/core and GPIO reference source hashes are retained in the
private source receipt. Pinned clock/pin-controller/I2C references and their
hashes are in `twi1-reference/sources.json`; the common PIO header has a
separate `twi1-reference/pio-header-source.json` receipt. The STK/DTS receipt is in the earlier
`work/pinephone-sensor-source-survey/manifest.json`. No downloaded reference
or Apple code is added to distributable source.
