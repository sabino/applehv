# 7E18 physical EP0 trace, run 1

The physical trace confirms a complete 18-byte FIFO copy and an issued IN send,
then a real bus reset at the next recorded PIO poll with no TX interrupt. It also
records a status command for SET_ADDRESS followed by the same reset/no-interrupt
pattern. It does **not** retain the first failing PIO operation: all 192 retained
events have zero result and zero latched error, and nine later attempted events
were discarded. Enumeration and IN ACK remain unaccepted. This third run of the
1 ms timer series is parked; no additional trial or protocol edit is part of this
analysis.

## Evidence and capture boundary

This is physical PinePhone evidence, decoded read-only after the owner's finite
trial; the helper did not use UART, access the phone, stage a profile or run a
guest. The final source capture is
`work/emmc-boot-20261006-001/usb-trace-run1/uart-live.raw`, SHA-256
`844437ba77e5754278289a30bb2085235217b6fafb13afb1e613bc7cc1b961f3`.
Its closed report records automatic Jumpdrive recovery after 154.059 seconds,
no panic, UART released and automount resumed. The protected-region recovery
check was still owned by the root agent; this draft does not assert its result.

The trace has one BEGIN and one END: ABI 1, 80-byte records, 15,392-byte ring,
capacity/count 192, attempted 201, overflow 9, frozen 1, counter 24 MHz.
Retained sequences 1–192 are continuous with strictly increasing timestamps.
There are no kind-3 FIRST_ERROR records, no nonzero recorded results or latched
errors, and no kind-19 ACK-exit records. The owner report records three resets,
three SETUPs and zero IN ACKs. Its final native transport/timer result is `-3`
and cleanup is `-5`.

Those codes are distinct in the original
[transfer contract](../../platform/native/pinephone-xnu-usb/transfers.h):
`-3 = AHV_USB_UNSUPPORTED`, `-4 = AHV_USB_NOT_READY`,
`-5 = AHV_USB_IO`. The outer UNSUPPORTED result must not be renamed a PIO I/O
error. The UART explicitly reports the third request's stock abort as IO `-5`,
then its submission as NOT_READY `-4` / IOReturn `e00002d8`; its exact first PIO
cause is beyond the retained range.

Private immutable copies and numeric decoding are in
`work/usb-ep0-trace-20261007-001/physical-decode-run1/`. The initial prefix copied
while capture was active is retained separately; only the final copy matches the
closed UART hash above. `decoded-events.json`, `decoded-summary.json` and the
receipt distinguish measured rows from the static inference below.

## Measured transaction sequence

Here `poll` is the PIO poll counter after descriptor publication, not the wrapper
`n` or total timer callback count. Cached CSR fields at a command row are older
observations; the table uses successful READ rows for hardware values.

| PIO poll / sequences | Retained observation |
| --- | --- |
| 13 / 33–49 | First real reset: INTRUSB `0x04`, address write/read 0, stock reset callback, ordinary abort and CSR0 readback 0. |
| 22 / 67–94 | TX interrupt 1 accompanies an 8-byte SETUP. Saved bytes `80 06 00 01 00 00 40 00` request the device descriptor. Preserve-only cancellations see CSR0 `0x0001`; the stock pre-submit abort during dispatch also sees `0x0001` and succeeds. |
| 22 / 95–97 | Existing FIFO write returns 18 of 18 bytes; software IN pending is set, and CSR0 command `0x000e` succeeds. This is a loaded packet and issued send, not an ACK or verified TX-ready readback. |
| 23 / 98–116 | Next poll begins 16.241 ms after send exit. INTRUSB read `0x0c` includes RESET `0x04` plus `0x08`; INTRTX is zero. Reset handling runs before the next EP0 CSR0 poll; ordinary reset abort clears CSR0 to zero. No post-send, pre-reset CSR0 sample survives in this path. |
| 25 / 121–146 | New SETUP bytes `00 05 01 00 00 00 00 00` request address 1. Both preserve-only guards see CSR0 `0x0001`. Address is staged as `0/1`. Stock zero-byte status request is admitted, and CSR0 command `0x004c` succeeds at stage 4 (status IN). |
| 26 / 147–168 | Next poll begins 47.126 ms after status-send exit. INTRUSB is again `0x0c` and INTRTX is zero. The third reset cancels the status work. After a successful ordinary abort/readback 0, the stock reset callback requests EP0 stall: commands `0x0068` occur, and an intervening fresh read observes `0x0028` (DATAEND plus SENDSTALL). Address remains zero. |
| 28 / 173–190 | TX interrupt 1 and an 8-byte new descriptor SETUP arrive. Fresh CSR0 is `0x0009` (RX-ready plus DATAEND), with both software directions halted and no IN packet pending. Both preserve-only cancellation guards succeed with that value; their exits and cancellation results are retained as zero. |
| 28 / 191–192 | During clear-control-halt, both software halt flags become clear. A command writes `0x0009`, followed by a fresh read of `0x0009`. Stage is still idle; preserve-SETUP is set. Sequence 192 is the last retained event. |

The reset-latch observations occur 16.244 ms and 47.129 ms after the respective
send exits, calculated from the 24 MHz recorded ticks. These are observed gaps,
not evidence that the host reset was caused by a particular driver bug. The
full timer report's maximum interval is 110.402 ms and maximum callback/poll
duration 19.586 ms; the requested 1 ms interval is not a measured uniform cadence.

The host kernel log records a full-speed attach, a device-descriptor read/all
failure `-71`, then another full-speed attach. It does not record accepted iOS
USB enumeration. This agrees with the zero-ACK/failed-enumeration result without
identifying why a send did not complete.

## Ordinary abort versus held SETUP

The trace proves that ordinary EP0 abort uses the existing physical sequence:
two CSR0 commands `0x01c0`, INTRTX acknowledgement 1 and a successful CSR0
readback of zero. Complete pairs are retained at sequences 5/6, 24/25, 40/41,
107/108 and 156/157. The latter two occur within the second and third reset
callbacks. An earlier cached CSR0 value in those command rows is not their
post-command hardware state; sequences 110 and 159 provide the actual readbacks.

The guarded preservation path is separately visible at sequences 77, 81, 90,
131, 135, 184 and 188. It preserves the held SETUP while retiring old software
work. Sequence 90 is the first descriptor's stock abort during dispatch: CSR0
`0x0001`, stage IN, held RX and dispatch set, pending/halt flags clear; it
succeeds without a `0x01c0` command. The other retained guards are outside stock
dispatch during preserve-only cancellation. In particular, the third request's
preserve-only guards accept `0x0009`; this alone does not establish whether its
later dispatch guard accepted that same value.

## What the overflow leaves unknown

The last retained row is the successful second clear-halt CSR0 read, before the
next clear-halt command and third stock dispatch. The UART independently proves
that the third stock descriptor request was dispatched and that its pre-submit
abort failed with IO `-5`. Neither the third dispatch's entry/exit nor that
abort's actual guard sample, access results, first-error source, or subsequent
service command is retained. Sequences 193–201 cannot be reconstructed as
measured rows from their count alone.

The precise missing discriminator is the first failure in that third stock
pre-submit abort: a failed existing register/INDEX operation versus an actual
successful guard sample rejected by the unchanged state check. A FIRST_ERROR
and its preceding read/guard rows would distinguish them, but no such row is
retained. No fourth hardware run is proposed.

There is a concrete static hypothesis. The original
[PIO guard](../../platform/native/pinephone-xnu-usb/musb_pio.c) permits DATAEND
in preserve-only cancellation, but rejects DATAEND, SENDSTALL or SENTSTALL while
`dispatching_setup` is set. The third request reaches clear-halt with measured
CSR0 `0x0009`; clearing SENDSTALL/SENTSTALL preserves its DATAEND bit. If the later
dispatch guard successfully read that unchanged value, it would reject with IO.
That condition is consistent with the UART failure, but the lost guard/read and
first-error records prevent treating it as the observed root cause. A failed
read or INDEX restore is also not excluded by this capture.

Likewise, the first descriptor's TX-ready/DATAEND state immediately before the
second reset, and the status handshake immediately before the third reset, were
not sampled by the original reset-first path. FIFO write success, CSR command
success, a SETUP TX interrupt, and a stale cached CSR value cannot replace those
missing handshake observations. Deferred address 1 was never applied in any
retained row.

This capture localizes the unobserved fault boundary and demonstrates genuine
FIFO/command/reset activity; it does not complete enumeration, prove the first
PIO fault, or authorize a speculative DATAEND/protocol change. Preserve the
source/test freeze and park this physical series at that boundary.
