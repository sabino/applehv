# 7E18 finite sensor parent wrapper

Offline checkpoint, 7 October 2026. The new original
`native_sensor_trial.c/.h` supplies the parent ABI without changing the raw
driver, bindings, input hooks or accepted profiles. No phone run or stock
rotation provider is claimed. See [the admission audit](7e18-sensor-unattended-admission.md).

`ahv_hardware_trial_run(Print,MapIO,MapDevice)` calls the existing
`ahv_sensor_trial_start(MapIO,MapDevice,Print,1,100)`. The compiled ARM code
places mode 1 in r3 and attempt limit 100 on the stack; r0-r2 are reordered
explicitly. `ahv_sensor_hardware_trial_poll()` returns the real finite tick
result. `ahv_hardware_trial_cleanup()` returns and caches the real bounded
stop result, including BUSY and restoration failure. No result is replaced
with success and no PMIC operation is added.

`ahv_hardware_trial_clean_status()` is an ARM `int(void)` cached check. It
requires a successful explicit wrapper stop first, then ABI-v1 reports and
CLOSED phases at trial/poll/diagnostic layers; stop requested; no busy, owned,
MPU/TWI/STOP pending, entry/report error or cleanup error. Historical operation
and TWI last errors stay in the underlying reports and are separate from
restoration success. It performs no bus transaction. The parent must close
rearm, acknowledge admitted work and perform its final cancellation first.
An admission count of zero is not callback join; all state and dependencies
remain resident until whole-reset.

Five focused unittest methods pass, including three new methods: nine new
host scenarios, 20 dirty cached-state counterexamples, actual finite
100-attempt MPU/TWI restoration on synthetic MMIO, retained operation error
after restore faults, stop during a sample/logger, foreign ownership, stale
stop acknowledgement and IRQ-preserving cached status. The original finite
adapter fixtures remain green. ARM synthetic composition proves current-slot
fit, explicit zero BSS, exports, no imports and overflow rejection.

The actual original 7E18 kernel regenerates the preserved binding header
byte-identically. The new wrapper is linked with the unchanged existing
finite module SHA-256
`9be60c596672160a17eb6d65cf388b9d1d2c64447a515c8e6e101c3a5e656214`.
The new flat is 16,944 bytes, SHA-256
`a9bbc1bc60ef50c30fcfff2012869fb088f146a2f41fb638c01a553d6bf8823d`,
CRC32 `0x6611de7e`, from `0xc0880000` through exclusive end `0xc0884230`.
There are no undefined symbols and 48,592 bytes remain in the sensor slot.

| Original wrapper entry | ARM address |
| --- | --- |
| RUN | `0xc0883be4` |
| POLL | `0xc0883c14` |
| CLEANUP | `0xc0883c18` |
| CLEAN_STATUS | `0xc0883c30` |

Commands, source hashes, symbols, disassembly and receipts are under
`work/sensor-parent-wrapper-20261007-001`; the native receipt is
`native-link1/receipt.json`, SHA-256
`5d80e11b3f8a87b83d0290376783a1e0ee4763ed8646ae46fa85bccdf74981ba`.
[Offline validation](../../validation/pinephone-sensor-parent-wrapper-2026-10-07.json).
Root still owns the exact parent/profile integration, full payload CRC before
BSS mutation, watchdog/RTC recovery, staging and protected readback. This
checkpoint alone does not admit a physical profile.
