# Original 7E18 input trial admission: software checkpoint

7 October 2026. This implements the retained parent protocol from the
[read-only quiescence audit](7e18-input-trial-quiescence.md), behind the explicit
`AHV_INPUT_TRIAL_ADMISSION` diagnostic macro. Source is frozen for root review.
No hardware, UART, staging, kernel text, initializer, layout, accepted profile,
shared builder or binding-table changes were made.

## Implemented boundary

[trial_admission.c](../../platform/native/pinephone-xnu-input/trial_admission.c)
and its [header](../../platform/native/pinephone-xnu-input/trial_admission.h)
provide a one-session CPU0 parent gate. Initial ready and every callback are
counted through their final rearm call. Sticky closing blocks later admission
and rearming; close returns BUSY while admitted work remains, including a call
from that same body. After count zero it calls guarded stock cancellation,
catching an already-approved rearm that queued after closing. No spin, sleep,
call free, release, BSS reset or reopen API exists.

The original button service is retained exactly once, while ready is counted.
The call allocation, module/code, state, cached reports, service reference and
mapped pages remain live until whole-system reset. A dequeued worker can enter
later, observe closing and return before service or hardware access. **Count
zero acknowledges admitted hardware work; it never joins all workers.**

The opt-in branches in
[native_buttons.c](../../platform/native/pinephone-xnu-input/native_buttons.c)
close before trial cleanup, track ready/callback exits, deny closed rearm,
record hard RUN/POLL errors, and require a separately verified clean status
before final halt. Existing sensor POLL `-3` (not-ready) and `-22` (TWI busy)
remain retryable observations. Hard operation errors persist independently
from later successful restoration. Failed cleanup retains resources and its
real return value; successful cleanup cannot erase an admission invariant
failure. Default touch, battery, storage and halt paths remain unchanged when
the diagnostic macro is absent.

## Exact ABI and runtime guards

The original 7E18 kernel SHA-256 is
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Runtime identity must match build `7E18` and that full original hash. Compile
admission additionally requires exact input allocate/delayed-entry/vtable
constants and sensor-only selection; foreign builds fail closed.

The original button vtable is `0xc065ad80`. Its retain slot `+0x10` is
`0xc015a64d`, and the retain wrapper dispatches through tagged-retain slot
`+0x24`, `0xc015a99d`. Both words are checked, as are the live object's vtable
and raw call fields (unqueued, expected callback, null param0) before adoption.
Raw allocation does not supply an implicit retain. A normal-thread call into
the verified stock retain path supplies the explicit service reference; no
release is attempted by the diagnostic.

| Untagged code region | Bytes | CRC-32 |
| --- | --- | --- |
| allocate `0xc002aad0` | 32 | `064584dc` |
| delayed entry `0xc002ae38` | 136 | `7c9c3c58` |
| cancellation `0xc002afa8` | 72 | `036067cf` |
| retain wrapper `0xc015a64c` | 32 | `e2b7eea5` |
| tagged retain `0xc015a99c` | 96 | `6f688602` |
| interrupt-stack predicate `0xc0069648` | 56 | `41d70e4c` |

These bounded guards may include adjacent code/literal bytes, and are not
claims about symbol-sized functions. They were verified against the preserved
original Mach-O. Cancellation returns prior queue membership only. The saved
worker dispatch gap remains as documented in the earlier audit.

Admission requires CPU0, IRQ-enabled SVC and a negative actual interrupt-stack
predicate. Short metadata guards preserve incoming CPSR/IRQ state. Stock
retain/cancel, logging, driver work and rearming run outside those guards.
This is the reviewed single-CPU route, not a generalized SMP lock.

## Header and later sensor-wrapper integration

The root's later build must supply these explicit private diagnostic fields:

- `AHV_INPUT_TRIAL_ADMISSION=1`, `AHV_INPUT_TRIAL_SENSOR_ONLY=1`.
- `AHV_INPUT_TRIAL_BUILD="7E18"` and
  `AHV_INPUT_TRIAL_KERNEL_SHA256` with the exact original hash above.
- Existing guarded `AHV_HARDWARE_TRIAL_RUN`, `POLL`, `CLEANUP`, both payload
  ranges/lengths/CRCs, and the reviewed native-poweroff lifecycle.
- ARM-aligned `AHV_HARDWARE_TRIAL_CLEAN_STATUS` inside one of those initially
  full-CRC-guarded payloads, returning `int(void)`.

`CLEAN_STATUS` is an original cached sensor-report verifier, not another
cancellation or join. After zero `CLEANUP`, it must require successful wrapper
stop plus ABI-v1 trial/poll/diagnostic reports, CLOSED phases, no busy/owned
claims, no MPU/TWI/STOP pending, and zero cleanup/report/entry errors. Preserve
historical sampling errors separately. The parent cannot replace this evidence
with cleanup's return value alone. If the guarded trial never entered at all,
there is no trial hardware session to restore.

The helper's independent pointer-free ABI-v1 report is 76 bytes. Its admission,
operation, last-poll and cleanup results remain available after closing. It does
not alias the 176-byte sensor-trial report. The existing sensor start's fifth
argument and the new sensor-only wrapper/module are outside this checkpoint.
No actual clean-status wrapper or profile was prepared here.

## Checks and preserved defaults

[Original synthetic fixtures](../../tests/input_trial_admission_test.c) and the
[Python wrapper](../../tests/test_input_trial_admission.py) pass 37 UBSan cases:
saved late workers, in-flight/self stop, racing rearm, ready overlap,
counter overflow/underflow, incoming IRQ preservation, all code/table/call
guards, failed cleanup, dirty clean-status report, retained service/call
ownership, retryable sampling and hard-error preservation.

Four separate compiled ARM executions exercise IRQ-enabled SVC, masked IRQ,
interrupt-stack rejection and non-SVC rejection, with real CPSR/metadata
instructions and preserved stack/IRQ state. The stock interrupt predicate is a
synthetic stub and initialized report state is injected for these cases; they
do not establish live firmware guard admission or physical context. The actual
freestanding ARM helper has no undefined imports. No Apple firmware is required
by these committed fixtures.

Macro-disabled object comparisons are byte-identical before/after: true 4A102
minimal and battery/touch variants, and the accepted 7E18 Camera input object.
Relinking the full accepted 7E18 input produces **27,304 bytes** and unchanged
SHA-256 `c87a9c4d532d7238496e5be4ab4c87d16c446eaec96541543b7ad6e7ccc867d5`.
All 54 frozen daily-production files were independently verified unchanged.

The synthetic opt-in parent links to **32,112 bytes**, no imports. Its addresses
and clean-status placeholder are a compile fixture, never a bootable candidate.
Negative compiles reject 4A102, missing clean status, a clean-status address
outside guarded ranges and non-sensor selection. The private receipts are in
`work/input-trial-admission-20261007-001`: `receipt.json`,
`default-identity.json`, `optin-closure.json`, and `focused-tests.log`.

Root owns the combined full suite/audit, fresh sensor-only wrapper and module,
slot/link/hook admission, guarded profile dry-run and eventual finite RAM-COW
trial. This source checkpoint admits no physical test. Future trials retain
early WDOG0, the finite 120-second pet lease and RTC T/F recovery; production
boot/runtime watchdogs remain off. Other USB timer, stock request and Camera
lifetimes remain separate contracts.
