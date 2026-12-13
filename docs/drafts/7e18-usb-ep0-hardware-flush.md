# 7E18 EP0: software cancellation versus hardware flush

Read-only diagnosis, 7 October 2026. The closed 1 ms timer trial received
seven resets and six SETUPs, accepted two 18-byte and four zero-byte stock
submissions, but counted no native IN acknowledgments and did not enumerate.
Its final timer report has 12,236 callbacks, 10,422 intervals below 2 ms,
1,807 at least 5 ms and a maximum 110.269070 ms. Faster polling did not
resolve enumeration; it also did not eliminate scheduling gaps.

The inspected closed UART file is
`work/emmc-boot-20261006-001/usb-timer-run2/uart-live.raw`, SHA-256
`e984e769ea45f1e217c4b6c360b0e09ddbceb5e811c1c2dfcb1031cc6b522bfa`.
The exact original kernel remains `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Static/closed-file receipts are in
`work/usb-ep0-hardware-flush-20261007-001/receipt.json`. No shared source,
build, live UART/device, staging, clock, PHY or automount operation was used.

## What is proved

Stock sender `0xc047fc8c` calls the gated EP `0x80` abort at its ARM
callsite `0xc047fcd4`, before submitting the new response at `0xc047fcf8`.
The abort gate reaches action `0xc047e0c0` and virtual slot `0x35c`.
The original lower abort detaches cancelled request chains and completes
them with the stock cancellation status; the native queue must retain that
ownership/exactly-once contract. This API does not prescribe MUSB CSR0
commands: the original lower controller is a different hardware implementation.

Current `native_controller.c` calls transport `flush` before queue abort,
including an empty EP0 queue. During `dispatching_setup`, `musb_pio.c`
preserves software control generation, stage and held-RX bookkeeping. It
nevertheless performs the following physical writes for EP0:

| Context | CSR0 command, written twice | Other operation |
| --- | --- | --- |
| SETUP replacement cancellation (`preserve_setup`) | `0x0180` | Write `INTRTX=1`, then read CSR0 |
| Stock pre-send abort (`dispatching_setup`) | `0x0180` | Write `INTRTX=1`, then read CSR0 |
| Ordinary control abort | `0x01c0` | Write `INTRTX=1`, then read CSR0 |

`0x0100` is FLUSHFIFO, `0x0080` services SETUPEND and `0x0040` services
RXPKTRDY. Omitting `0x0040` therefore does not itself preserve hardware RX:
the retained Mentor register description says EP0 FLUSHFIFO resets the FIFO
pointer and clears TXPKTRDY/RXPKTRDY. It warns that using FLUSHFIFO without
either packet-ready bit can corrupt data. TI's implementation documents the
same clearing behavior but calls the no-ready case ineffective, so that
implementation-specific difference must not be resolved by assumption.
Neither description establishes a data-toggle reset from this command.
[Mentor MUSBMHDRC guide, CSR0H peripheral definition, PDF page 39](https://linux-sunxi.org/images/7/73/Musbmhdrc.pdf),
[TI USB controller guide, table 63](https://www.ti.com/lit/ug/sprufm9h/sprufm9h.pdf).

The double write is unconditional. If the first flush clears the only ready
bit, the second is issued without a packet-ready condition. The current
post-write check does not reject cleared RX when `preserve_setup` or
`dispatching_setup` is true, and it cannot prove a valid FIFO/control phase.
Those are source-level facts; the closed run did not capture either write's
CSR0 history or the actual A64 response to it.

Linux v6.12's ordinary peripheral SETUP/response path uses no CSR0
FLUSHFIFO: it reads SETUP, disposes of old software work, services RX for
control-IN, and later loads the response and writes TXPKTRDY/DATAEND. It
services SETUPEND when that bit is observed. Its EP0 dequeue is unsupported;
it is a behavioral reference, not an implementation of Apple's abort API.
The native service-RX ordering differs from this reference and remains a
separate question. [Pinned peripheral EP0 source](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_gadget_ep0.c).

Sunxi's driver uses indexed EP registers and reads interrupt latches once,
then acknowledges the sampled bits by writes; peripheral reset explicitly
sets FADDR to zero with EP0 selected. Current native poll already has those
sampled values, while EP0 flush also writes the TX interrupt acknowledgment
bit outside that poll acknowledgment. [Pinned sunxi controller glue](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c).

## Hypothesis and smallest discriminating trace

The pre-send hardware flush is unnecessary if the prior hardware transfer
has already been retired and this abort has only old software requests to
cancel. Repeated flushes may also destroy the held SETUP/control state.
This is a concrete hypothesis, not an established cause of this run's zero
ACK count. That count does not distinguish no FIFO load, no host handshake,
a lost interrupt acknowledgment or a software completion-state rejection.
No trace here proves data-toggle state or electrical behavior.

Use a small opt-in RAM event ring, bounded to the first few SETUPs through
their next reset/stall. Store sequence, counter timestamp, poll number,
control/endpoint generation, stage, pending, held-RX and setup-dispatch flags.
Each event also needs a validity/source tag for its register observation.
Mark overflow explicitly; dump outside the control/poll critical path.

| Event | Record existing observations and commands; no speculative read |
| --- | --- |
| Poll latch sample/ack | Existing INTRUSB/INTRTX/INTRRX values before acknowledgment, every actual acknowledgment value and result |
| EP0 entry and later existing CSR reads | Raw CSR0 value and return code, including flush's existing post-write read; retain the observation's timestamp rather than calling a cached value immediate pre-write state |
| SETUP admission/stock dispatch | Eight bytes already copied from FIFO, control generation and entry/exit state; never reread FIFO |
| Abort | Reason/context, queued request count/known hardware-pending state before cancellation, each exact CSR0 command and INTRTX write/result |
| Response submission/FIFO load | Submitted size/return, existing `next_in` result and byte count, actual FIFO-write count/result and subsequent CSR0 command/result; no FIFO inspection afterward |
| FADDR change | Existing staged/applied values, indexed FADDR write and its existing readback/result; cached verified address on other events |
| ACK admission/rejection | Captured TX bit0, CSR0, pending/stage/generation and the chosen branch; existing completion actual/status |

Record only changed CSR/latch state, actual commands, first subsequent poll
after a send, and a few bounded pending milestones. Do not print for every
1 ms callback. Do not add interrupt-latch reads, write acknowledgments for
diagnostics, touch FIFOs again, or change endpoint INDEX selection beyond
the existing access. The next ordinary CSR0 read supplies post-send evidence;
an added immediate read is not required for the first trace.

For an 18-byte final data packet, current software should record the real
18-byte FIFO load followed by CSR0 command `0x000e`, after the earlier RX
service. For held no-data status it should record `0x004c`; DATAEND must
clear with genuine TX evidence before status completion/address application.
These are expectations from the inspected native path, not observations of
the closed run. If TXPKTRDY clears and bit0 is sampled but completion is
rejected, investigate state/generation. If the packet remains ready until
host reset, the trace cannot by itself decide protocol, address or PHY cause.

The smallest candidate after localization is to separate queue cancellation
from physical EP0 retirement within the already narrow setup-dispatch path:
cancel/detach old software work without CSR0/interrupt writes when proven
hardware-empty. Keep real reset, pending-transfer cancellation, replacement,
stall and teardown semantics intact. Test actual pending work and reentrant
callbacks before staging; do not suppress all flushes or invent a toggle
reset. This study changes nothing and authorizes no additional physical run.
