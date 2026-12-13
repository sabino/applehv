# 7E18 bounded EP0 RAM trace

Status: original opt-in diagnostics implemented and tested in synthetic host fixtures;
the exact-build native module is compiled, but has not been installed or executed in
QEMU or on the phone. USB enumeration and IN ACK remain unaccepted.

The preceding physical run, `work/emmc-boot-20261006-001/usb-flush-run1`, recovered
automatically after 154.067 seconds. It recorded three real resets and three SETUPs,
then transport UNSUPPORTED `-3`, timer fault and I/O cleanup `-5`, with zero IN ACKs and
no panic. After the third reset, the stock family rejected SET_ADDRESS
`00 05 0017`, cancelled successfully, then cancelled a descriptor request with
`-5` and rejected its 18-byte submission. That UART does not identify the first
failed PIO operation or prove that the held-SETUP guard caused the fault. The next
capture should settle that fact before any further protocol change.

## Scope and preservation

Only [musb_pio.c](../../platform/native/pinephone-xnu-usb/musb_pio.c),
[musb_pio.h](../../platform/native/pinephone-xnu-usb/musb_pio.h) and the existing
[finite trial wrapper](../../platform/native/pinephone-xnu-usb/native_transport_trial.c)
change. `AHV_USB_EP0_TRACE=1` enables the instrumentation; absent or explicitly zero
compiles it out. The existing `AhvMusbPio` layout, transport callbacks, queue
operations, MMIO/FIFO operations, clock/PHY handling, watchdog ownership and
held-SETUP repair are preserved. There is no new build API or production entry.

The trace copies values from existing reads, issued commands, saved SETUP bytes,
FIFO return counts and the PIO state. It never reads a register, latch or FIFO to
obtain another observation, never clears an interrupt, never completes a request,
and never substitutes an ACK. Timestamps read the existing architectural counter;
the trial's unchanged frequency guard requires 24 MHz. Tracing adds CPU/RAM work
and can alter timing, so a traced capture is diagnostic evidence, not a production
performance result.

## Retention and dump

One native PIO owner has a 192-event first-event buffer, reset by PIO initialization.
Each event is 80 bytes; the complete ring is 15,392 bytes. There is no wrapping:
the first events remain intact when full, and `attempted` and `overflow` disclose
subsequent discarded events. Unchanged zero interrupt reads and unchanged CSR0
observations are filtered. Nonzero interrupt observations, actual interrupt
acknowledgement commands, changed/error CSR0 samples and the first ordinary CSR0
read after an actual CSR0 command are retained. A pending IN packet has additional
milestones at 64, 256 and 1,024 polls after send. Overflow can therefore leave a
later fault outside the retained records; it must not be interpreted as evidence
that no later operation happened.

At an actual trial fault, its cutoff, explicit cleanup or failed start, the wrapper
freezes the ring through the existing controller command gate. It exits the gate
before printing `AHV_USB_EP0_TRACE_BEGIN`, bounded event rows, and `END`, at most
once. Timer/transport cleanup precedes the fault/cutoff dump. A gate failure emits
`UNAVAILABLE` and does not read the live ring without serialization. There is no
per-poll or per-millisecond trace UART output.

## Reading the rows

Every row records the event and cached-CSR timestamps separately, poll number,
control and EP0 IN/OUT generations, stage, state, current/pending address, control
length and byte counts, packet bytes, operation result and the first latched PIO
error. A cached `csr-valid=1` only identifies a successful previous CSR0 read at
`csr-tick`; it is not an immediate pre-command hardware snapshot.

`valid=1` on a read means its callback succeeded. An errored read's output value is
invalid and recorded as zero. On a command it means the issued argument is known;
the operation result still determines whether the callback accepted it, and a
failure may have reached silicon. A derived-state event uses only its identified
state/count; it is not a hardware observation. IN packet byte counts are invalid
when the existing `next_in` callback fails. Address-apply output is valid only
after the existing write, readback and INDEX restore all succeed.

| Source | Meaning |
| --- | --- |
| 1 / 2 | Existing 8-bit / 16-bit register read |
| 3 / 4 | Issued 8-bit / 16-bit register command |
| 5 | Existing software state or callback result |
| 6 | Eight saved SETUP bytes, little-endian words in `value` and `aux` |
| 7 | Actual FIFO copied count in `value`, requested count in `aux` |

| Kind | Event |
| --- | --- |
| 1 / 2 / 3 | Read / command / first latched error |
| 4 / 5 / 6 | EP0 flush enter / held-SETUP guard read / exit |
| 7 / 8 | Queue cancellation enter / exit |
| 9 / 10 / 11 | Saved SETUP / stock dispatch enter / exit |
| 12 / 13 / 14 | Existing next-IN result / FIFO read / FIFO write |
| 15 / 16 / 17 | Send exit / next ordinary poll / pending milestone |
| 18 / 19 | ACK decision / existing ACK callback result |
| 20 / 21 / 22 | Reset / address stage / address apply |

`state` bits 0–12 are respectively held RX, SETUP dispatch, preserve SETUP,
IN pending, OUT pending, IN halted, OUT halted, resetting, status ACK, final packet,
polling, connected and initialized. `stage` uses the existing enum:
0 idle, 1 IN, 2 OUT, 3 wait-status-IN, 4 status-IN, 5 status-OUT.
These are the PIO pending flags and generations; they do not purport to report an
unobserved stock-family queue depth.

For ACK-decision events, `value` bits 0–4 mean actual TX interrupt, IN pending,
CSR0 TX-ready, IN halted and status DATAEND. `aux` is the CSR0 sample already read
by the original poll. ACK exit records the actual callback result after the
unchanged decision. Ordinary abort remains observable separately from the narrow
SETUP cancellation: the former issues its existing two `0x01c0` CSR0 commands,
INTRTX acknowledgement and readback, while the latter records its actual guard
and software cancellation without adding a hardware flush.

Useful existing register offsets are INTRTX `0x44`, INTRRX `0x46`, INTRUSB `0x4c`,
CSR0 `0x82`, RXCOUNT `0x88`, FADDR `0x98` and INDEX `0x42`. The first-error source
preserves an INDEX-access failure too. CSR0 identification tracks only INDEX
values already obtained by successful existing operations; no extra INDEX access
is made. The first-error row distinguishes an actual callback failure from a
derived guard/count failure and remains the first error even through cleanup.

## Compiled proof and inputs

Private evidence is in `work/usb-ep0-trace-20261007-001/`: preserved pre-edit
sources, copied input command vectors, all actual build commands, per-build
receipts and `build-receipt.json`. The original kernel is unchanged:
`work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`,
7,942,144 bytes, SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
The USB binding table SHA-256 is
`38e3f6c5873f2ac1e1f874fa6e1f9ce8912fb25f418e84ad148a9e94b860e50e`.

The original native-build2 source hashes, objects, ABI headers, timer trial flags
and flat link vectors were verified before reuse. Recompiling the current source
with tracing absent reproduced all 15 USB objects, the combined USB object, trial
object and complete retained B602 flat byte for byte. The other USB sources and
headers were rechecked unchanged.

| Build | Flat bytes | SHA-256 |
| --- | ---: | --- |
| Trace absent | 60,448 | `1f1c201421d214ea3c15006044d309e597d55f3b908ea90058e5b8da5c362662` |
| Trace enabled | 80,793 | `b4e3f916b6338722afe87fc6850a75ded9a999c8a336f60bcce2ebd1aade3182` |

Both linked images have no undefined symbols and no relocations, with the same
existing `0xc0860000` base and `0xc0880000` limit. The enabled module's aligned
end is `0xc0873b9c`. Its run/poll/cleanup symbols are respectively `0xc086c428`,
`0xc086ca68`, and `0xc086ce8c`; the disabled entry addresses must not be reused.
Per-build receipts retain all symbol addresses and CRC32 values.

The timer candidate preserves the explicit synthetic serial
`ff657590e66193a08be205625f8f529d40ed3cb2`, SHA-1 of the ASCII seed
`AppleHV PinePhone 7E18 local USB research`. It is a diagnostic serial; matching
stock lockdownd's identity and ordinary pairing remain unverified. No guest
identity, signature, activation or userland code is changed by this step.

## Focused checks and next acceptance

[The new host tests](../../tests/test_usb_ep0_trace.py) pass three cases covering
real fixture commands and error provenance, unchanged MMIO/FIFO operations,
bounded overflow/freeze, and one dump outside the serialization gate at fault,
cutoff or gate failure. Synthetic cases exercise held-SETUP guard rejection,
ordinary hardware abort, packet FIFO count, real fixture ACK, failed register
reads/commands and address stage/apply. Absent and explicit-zero native objects
are identical. AddressSanitizer bounds checks and UBSan are enabled in the new
fixtures; leak checks are disabled because the tool's ptrace environment does not
support LeakSanitizer and these fixtures allocate no heap.

The existing PIO test and both transport/timer-wrapper tests also pass: six Python
tests total across these three affected files. This proves the compiled and
synthetic contracts, not silicon timing, enumeration or stock Apple execution.

The owner may stage one finite, captured hardware trial with the unchanged
watchdog/recovery discipline. Acceptance for this diagnostic step is a bounded
serialized dump that identifies the first actual failing operation or records
overflow/absence honestly, plus automatic recovery. A first genuine IN ACK,
successful enumeration and ordinary pairing remain separate subsequent gates.
If the capture cannot discriminate the cause, preserve it and park this series
instead of adding speculative protocol changes.

The later [physical decoder](7e18-usb-ep0-physical-trace-run1.md) records the
actual captured run and explicit overflow. The compile-time proof above is
historical; default-off source identity is preserved.
