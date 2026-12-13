# 7E18 first-fault and final-event capture

AHV-036, 7 October 2026. The post-STALL repair physically passes stock config9/62
and SET_CONFIGURATION1→0→1. Linux enumerates05ac:1290 and stock usbmuxd briefly
sees it. Stable connection remains unaccepted. Its later ARGUMENT(-1) fell
outside the original512-event capture (908 attempted/396 overflowed).

The opt-in trace keeps those original512 ABI1 rows and adds a separate64-row
chronological tail plus one immutable first-error row. Event layout/numbers
remain80 bytes/ABI1; supplemental storage is5,224 bytes. Sequence numbers,
head-gap and overflow remain explicit. Missing middle events remain missing.
The dump freezes both captures under the existing controller command gate,
then emits outside the gate after trial cleanup. A timer error alone does
not fabricate a PIO first-error record. USB/MMIO behavior and hot-path logging
are unchanged; default objects compare byte-identical to the pre-edit sources.

All65 CTests/763 Python tests pass, including actual C ASAN/UBSAN fixtures,
14 gated dump scenarios and protocol-signature comparison. The flat module
is113,113 bytes with17,956 bytes of slot headroom. Accepted input reconstructs
identically; the kernel and other loaders are unchanged. Offline staging
publish/restore and actual guarded AHVBOOT staging pass. The watchdog/RTC/COW
trial has returned automatically; all12 protected intervals and665 staged
files pass recovery, with clean filesystems and automount resumed.

The independent first-error row915 records RXCSR WRITE16 at0x86 with0x0046.
The native0x11fd mask correctly rejects its read-only FIFOFull bit0x0002 before
MMIO. Host17 completed controls include config9/62, strings and configuration
1→0→1; the last serial response ACK is row914. Bulk OUT acknowledgement
echoes the FIFOFull status into its command. The fresh RXCSR value/INDEX itself
is not directly retained; endpoint2 is correlated from the RX latch/configuration.
Normalize that command, preserving WZC and the strict mask. Stable connection
and local pairing/services remain pending.
[Validation](../../validation/pinephone-usb-trace-tail-2026-10-07.json).
