# 7E18 quiet USB trial: address works, configuration fails

7 October 2026, AHV-036. The root ran the same guarded `quiet1` profile with
bounded host usbmon and exclusive UART. Two earlier authentication windows
expired before boot; they are admission failures, not USB trials. The third
authenticated capture completed and recovered to eMMC Jumpdrive in 154.110
seconds without buttons. Physical USB acceptance remains false.

## Observed progress

The quiet flag suppresses synchronous control-submit/abort and periodic
transport UART prints. It changes no protocol, MMIO or interrupt routing.
The capture retains all 16 attributed host events and all 390 device trace
events, with zero dropped, withheld or truncated host events and zero device
overflow. usbmon observes HCD control URBs, not individual wire-stage ACKs.
Linux device number 10 and the actual device-side address 62 are distinct.

- Default-address device descriptor: host success, all 18 bytes.
- SET_ADDRESS62: device SETUP191, stage205, status command208, real completion
  decision216, verified FADDR write/readback219, stock ACK exit220.
- Status-command to verified address: 1.136083 ms. This is not measured
  status-IRQ-to-FADDR latency. Stock dispatch takes 8.917 microseconds, versus
  6.608750 ms in the preceding verbose run; the next poll follows the status
  command after 1.092042 ms, versus 16.263583 ms.
- Addressed device descriptor: host success, all 18 bytes, 81.181 ms URB.
- Three device-qualifier requests: actual STALL, host EPIPE (-32), zero bytes.
- First configuration header request: host EPROTO (-71), zero bytes;
  two retries also fail. The kernel reports that it cannot read configurations.

The matched quiet run therefore advances beyond the previous address fault.
It supports UART logging as a latency contributor, without proving it is the
only timing issue: 1,014 of 9,039 callback intervals still exceed 5 ms, and the
maximum is 108.920500 ms. No interrupt route was installed. The owner's
conditional direct-FADDR IRQ change is not triggered by this run.

## Exact first fatal software fault

After the qualifier STALL, CSR0 retains DATAEND. Our EP0 `stall(on)` command
contains DATAEND (`0x0068`); the new configuration SETUP sees CSR0 `0x0009`
(RXPKTRDY plus DATAEND). Cancellation preserves its FIFO, and clear-halt
writes `0x0009` back twice. During stock configuration dispatch, the family's
pre-submit EP80 abort reaches the held-SETUP flush guard:

1. SETUP368 is GET_DESCRIPTOR(Configuration), length9.
2. Dispatch381 invokes the real stock family.
3. Flush382/384 reads CSR0 `0x0009`.
4. FIRST_ERROR385 records AHV_USB_IO (-5): the strict dispatch-time guard
   rejects DATAEND. No configuration bytes are loaded into FIFO.
5. Outer service subsequently fails with UNSUPPORTED (-3), cleanup retains
   the I/O error, and the watchdog returns to Jumpdrive.

This identifies the first fatal adapter guard and its precise register state;
it does not identify individual host wire transactions. Keep the guard strict.
The next candidate should correct unsupported-request STALL command semantics
and prevent clear-halt/new-SETUP from echoing an obsolete DATAEND command,
while preserving the saved SETUP, genuine cancellations and FIFO ownership.

The Mentor-compatible reference distinguishes unsupported read requests
(SERVICEDRXPKTRDY plus SENDSTALL) from successful completion with DATAEND:
[TI SPRUFM9H, section2.7.1.1.3](https://www.ti.com/lit/ug/sprufm9h/sprufm9h.pdf).
Use it only for controller semantics; no implementation code is copied.
The full-speed-only device-qualifier rejection remains required and must not
be converted to fabricated descriptor success.

## Acceptance and evidence

The next physical gate is: qualifier STALL, fresh held configuration SETUP,
successful real 9-byte configuration header and full configuration transfer,
then a persistent `05ac:1290` entry in laptop `lsusb`. Pairing, ideviceinfo,
syslog and AFC remain unaccepted. Keep the early watchdog, finite pet lease,
RTC T/F recovery, RAM-only writes and full protected readback.

Private raw evidence lives in
`work/emmc-boot-20261006-001/usb-quiet-run3/`; its report, UART and usbmon
hashes, synthetic replay and recovery are pinned in the
[quiet validation](../../validation/pinephone-usb-quiet-2026-10-07.json).
The preceding verbose capture remains separately pinned in the
[calibrated validation](../../validation/pinephone-usb-calibrated-2026-10-07.json).
