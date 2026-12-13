# 7E18 raw-sensor unattended admission

Read-only AHV-038 checkpoint, 7 October 2026. **The raw driver/finite adapter is
source-tested, but no complete stream profile is admitted yet.** The remaining
work is a small original parent wrapper, current-slot placement and callback
lifetime integration. This audit ran no builds/tests, hardware access, UART,
SSH, mounts or staging and changed no source or accepted profile.

## Reverified baseline

The original 7E18 Mach-O is 7,942,144 bytes, SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Selecting the current binding table and checking its 52 immutable prefixes,
22 LIS method words and three parent method words regenerates an identical
private header. No unknown-build/4A102 fallback exists. Raw diagnostic runtime
CRC guards use only main-kernel `dynamic_cast` at `0xc015984d` and uptime at
`0xc001abd9`; it makes no Apple ABI call and needs no kext/metaclass constructor.
`native_provider_ready` stays false. See [bindings](../../applehv/sensor_bindings.py)
and [the existing coverage evidence](7e18-sensors-coverage.md).

The 6 October composition's source/header/object and report hashes still
match their immutable receipts. Its final flat is 16,568 bytes, SHA-256
`24be685340fe5b5e9d3c46fc13e63947f83ea4104eecb4d99c989b004cb4a89d`,
CRC32 `0x3a2c6618`. It includes zero-filled BSS and no undefined imports.
The historical focused log passes 25 tests; the root's newer combined log
passes 65 CTests and 741 Python tests with zero skips and includes all 26
sensor unittest methods. These were inspected, not rerun by this audit.
The newer log's SHA-256 is
`f15ab98bbe4f86436470186a3a4dcd0f09dbe247706532d7097ccbf5ca07ebb0`.
[Finite-trial validation](../../validation/pinephone-sensor-finite-trial-2026-10-06.json).

The actual closed restart-trial4 UART is
`work/usb-device-7e18-20261005-001/physical7/run1/uart-live.raw` (37,036 bytes,
SHA-256 `799de761e3c100661f282c8e308c2243ade1ed63ebaad1273ccd80d1430129ff`).
It records real identity `68`, prior power/config `48/3f/00`, awake
`08/07/00`, sample `(888,-2160,57504)` at ticks `0:36f58b26`, then retryable
`-3`; cleanup is zero with `M=0 T=0 STOP=0`. The caller immediately retried
rather than spacing reads. This establishes one genuine sample and successful
restoration, not continuous sampling, phone-axis calibration or stock rotation.
[Physical localization](../../validation/pinephone-restart-localization-2026-10-05.json).

## Smallest useful candidate

Reuse the original `diagnostic-poll` component plus `trial_poll.c` only. Select
**mode 1, temporary wake, limit 100 actual attempts**. The recorded prior sleep/
standby state means mode 0 can correctly produce no samples. Mode 1 owns only
MPU sleep/cycle, acceleration standby and range bits and restores them; it
requires existing power and adds no PMIC/supply write, reset, gyro enable,
axis transform, HID event, ALS/proximity or vibrator operation.

Use a fresh sibling of the checked
`work/daily-profiles-20261007-001/iphone313-daily3-cow1204` trial policy:
16-second initializer-entry WDOG0, exact-build timer pets with a finite
120-second counter lease, RTC T/F recovery, and 32 MiB RAM COW at `0x5a000000`.
All manifest file hashes in that base were reverified. Production menu files
keep their watchdog-off policy and remain unchanged. The attempt limit bounds
sample/readiness logs, not recovery time: at the existing 40 ms input cadence,
the 100 ms sample gate normally gives about 120 ms between attempts, plus
service time. Limit restoration should occur well before the outer lease;
only the early/finite watchdog and RTC record guarantee recovery from a stalled
thread. A 120-second pet lease is not a 120-second power-on-to-Jumpdrive time.

The old flat's `0xc07e8000..0xc07f0000` link is **historical proof only**. The
accepted enlarged arena reserves sensors at physical
`0x50880000..0x50890000`, virtual `0xc0880000..0xc0890000`, below first free
`0x50900000`. Relink into that 64 KiB slot and create a fresh no-import,
BSS/fit/symbol/full-hash/CRC receipt before composing a profile. Do not add a
second full input image or merge duplicate strong memory helpers. Camera/input
and the reserved USB slot retain their own boundaries.
[Current region contract](../../specs/guest/native-driver-regions.json).

A metadata trap remains in the renamed
`work/emmc-boot-20261006-001/iphone313-emmc-daily-cow1/manifest.json`: its loader
paths still name `/profiles/iphone313-daily3-cow1204/`. This audit does not repair
it. New candidate scripts **and** loader metadata must name the same new
profile; do not inherit those stale paths or weaken stage checks.

## Native entries and contexts

The following addresses are only those of the reverified **old flat**; use
new linked symbols after relocation.

| Entry | Old address | Required contract |
| --- | --- | --- |
| `ahv_sensor_trial_start` | `0xc07eb60c` | AAPCS `int(MapIO,MapDevice,Print,mode,attempt_limit)`; fifth argument on stack; CPU0, IRQs enabled; one selection per boot. |
| `ahv_sensor_trial_tick` | `0xc07eb7c0` | CPU0, IRQs enabled. At most one attempt per 2,400,000 counter ticks; `-3` is retryable. Hard errors close admission and remain visible. |
| `ahv_sensor_trial_stop` | `0xc07eb9ec` | Close admission before restoration. Busy/error retains ownership and must block halt. Retry after admitted work acknowledges completion with IRQs enabled. |
| `ahv_sensor_trial_report` | `0xc07eba9c` | CPU0 cached atomic ABI-v1 report, 176 bytes; safe with IRQs masked. Embedded 136-byte poll report at offset 40, 72-byte diagnostic at its offset 64. Failure leaves output unchanged. |

The mapper returns a page-aligned starting VA; Device mapping must return
exactly VA+4096 for `[physical,physical+4096)`, attribute argument 3. Two
caller-owned boot-resident pages map CCU/PIO `0x01c20000` and TWI1
`0x01c2b000`. CNTFRQ must be 24 MHz. Logger calls occur outside the masked bus
transactions. Never call the legacy raw or poll exports separately while the
finite adapter owns the session, and never reinitialize BSS to reopen it.

## TWI ownership and driver coexistence

TWI1 uses PH2/PH3; touch uses TWI0/PH0/PH1. The current camera SCCB path is
GPIO PE12/PE13, not TWI1. Its capture gates/resets and pin registers are
separate from the sensor lease. The shared page mapping itself is not shared
controller ownership. No stock sensor provider or STK session may operate on
TWI1 during the raw trial.

The sensor checks existing APB2 with mask `0x0303001f` equal to `0x01000000`;
it never retunes that clock. Owned fields are CCU gate/reset `+0x06c/+0x2d8`
bit 1, PH2/PH3 mux at PIO `+0xfc` mask `0xff00`, TWI clock mask `0x7f` and
control BUS/ACK/INT_EN. Exact pin functions 0/2/7 are admitted; GPIO outputs,
IRQ 6 and reserved states are rejected. An interrupt-enabled/busy controller,
manual low line or non-idle bus is rejected before a transaction.

All field transactions run under the injected CPU0 IRQ-preserving guard.
Each transfer checks its owned prerequisites and controller clock, uses
repeated START/final-byte NACK and commits output only on success. The native
budget is 5 ms plus a separate bounded 5 ms STOP cleanup. This serializes our
bounded MMIO transactions; it is not a multi-CPU bus arbiter or permission for
another driver to use the same pins/registers. Keep existing single-CPU and
exact-owner conditions. Existing handoff differences require no new sensor
power or clock write. [Handoff ownership table](../120-pinephone-firmware-handoff.md).

Cleanup stops sampling, retries only an owned pending STOP, restores MPU
owned fields with readback, then restores controller/pins/reset/gate in
reverse dependency order. A conflict, NACK, failed STOP/restore or foreign
session remains a real error; clocks/pins/objects needed for retry remain
owned. Cached operation errors remain distinct from cleanup success.

## Concrete parent gaps before admission

1. The current generic input RUN ABI is `int(Print,MapIO,MapDevice)`; it cannot
   call the five-argument sensor start directly. Add an explicit original
   wrapper selecting mode 1/100 attempts, with RUN/POLL/CLEANUP exports, or a
   separately reviewed exact stream ABI. Disable the old three-immediate-read
   USB/sensor trial and all native USB lease/publication for this candidate.
   `hardware_trial.py` still accepts only the old `diagnostic` component and
   old reservation. Keep that rejection unless a strict new component/receipt
   path is implemented; do not mislabel this object as the old diagnostic.
2. Verify the full freshly linked flat CRC once **before** any entry mutates
   BSS. Record every new loader length/CRC and exact kernel RAM hook word when
   rebuilding input; preserve original-kernel/hash/ISA guards. Neither the
   old fit receipt nor a successful linker call proves profile admission.
3. Put parent closing/rearm admission and admitted-callback count under the
   same CPU0 metadata guard. Hold the count through the final rearm decision.
   Start/tick/report on normal IRQ-enabled thread context; retain hard errors.
   Before shutdown, close rearm, cancel the delayed input call and wait for
   admitted-work acknowledgement while scheduling/IRQs remain available.
   Do not wait inside that same callback or under the IRQ lock.
4. Exact 7E18 `_thread_call_cancel` is Thumb `0xc002afa9`; its 16-byte prefix
   was reverified as SHA-256
   `6b1e8ea53923320b3df6eeb1a04bf20dc2917692fbefd1a03d085b2e7c8112cc`.
   Cancellation reports queue membership, not callback join. A worker can
   already hold a dequeued callback; that late entry must see closing and
   exit without sampling/rearm. Keep callback/module storage boot-resident.
5. Only joined/admitted work plus zero stop and a clean cached report (CLOSED,
   no busy/owned/MPU/TWI/STOP/cleanup pending) permits final halt. Current
   `native_buttons.c` calls trial cleanup before setting
   `native_power_stopping`, never cancels `poll_call`, ignores POLL's result
   and unconditionally rearms after the callback. Its final poweroff condition
   checks stopping/native USB-input restoration, not a sensor cleanup latch.
   A trial cleanup call alone does not close those boundaries. Fail closed and
   retain retry state; do not convert BUSY or operation failure to success.

The existing synthetic finite adapter tests cover stop during open/read/
logging, retryable readiness, hard failures, foreign ownership, stuck STOP and
failed restoration. They do **not** exercise the parent input cancellation,
rearm or final-halt integration above. The smallest new fixture must prove
late dequeued entry, in-flight stop, denied rearm, failed cleanup retaining
ownership and cached successful cleanup before halt, with the actual new ABI.
A new profile's full layout/dry-run/publish/restore checks then remain the root's
responsibility. No physical trial is admitted by this document.

## First unattended observation gate

One finite candidate can record actual identity and at least 20 valid raw
samples spanning at least two seconds with monotonically progressing native
counter timestamps, no catch-up bursts and no fatal/error suppression.
Repeated axis values at rest are valid; characterize magnitude and jitter
without inventing a phone-coordinate transform. Record NOT_READY separately;
it must not terminate a healthy stream. Require limit/explicit stop and clean
MPU/TWI/STOP state, then automatic RTC F Jumpdrive recovery and the existing
full protected-region/file/photos checks. No owner motion question, physical
axis/rotation acceptance or new PMIC experiment is part of this first gate.

The audit receipt is
`work/sensor-unattended-admission-20261007-001/receipt.json`. It records current
source/firmware/old-artifact hashes, exact historical MPU lines, checked base
files, full-suite provenance and the unresolved parent gaps. The earlier
focused-test receipt hashes a pre-final draft wording; the final handoff and
current source document match. Both historical receipts remain untouched.
