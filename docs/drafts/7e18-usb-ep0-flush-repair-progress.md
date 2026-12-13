# 7E18 EP0 flush repair: original native candidate

7 October 2026. This implements the narrow follow-up authorized after the
[read-only hardware-flush diagnosis](7e18-usb-ep0-hardware-flush.md).
Only `musb_pio.c` and its existing original C fixture changed. No Apple
text, binding ABI, timer, input, PHY, clock, staging or phone operation changed.

During an admitted SETUP's stock pre-send abort, the adapter now verifies
RXPKTRDY and absence of TXPKTRDY/SETUPEND before retiring obsolete software
EP0 work. Dispatch additionally requires the expected held-RX phase, no
hardware DATAEND/stall, and no software pending/halted endpoint. Inconsistent
state returns a retained I/O error before CSR0 or interrupt writes and before
queue cancellation; recovery owns that retained state.

The preceding SETUP replacement cancellation must preserve the saved SETUP
too: its `preserve_setup` path formerly issued the same destructive flush.
That path verifies RX ready and no TX/SETUPEND, then retains its existing
logical invalidation and exact queue cancellation without hardware writes.
The earlier observed SETUPEND-service operation remains intact. Normal
external abort/reset/stall/teardown paths remain intact; this does not claim
to resolve every ordinary-abort/double-flush question in the read-only draft.

The fixture now models the primary documented EP0 FLUSHFIFO behavior:
clear both packet-ready bits and reset the shared FIFO pointer. It previously
cleared only TX, falsely allowing the held-RX assertion to pass. The direct
stock-style pre-send test proves RX ready, FIFO read position, protocol
generation/stage and the existing interrupt latch survive, while an obsolete
queued request receives one real cancellation. The ordinary presentation
fixture then loads the response and waits for its simulated genuine ACK.

Eleven inconsistent dispatch cases fail closed without command/IRQ writes
or invented completion. Existing replacement, short/ZLP, control-OUT,
address/status, external abort, stall, retained-failure and callback tests
remain green. Added reset coverage proves a coalesced old TX latch cannot
acknowledge a cancelled request. These execute original synthetic models;
they do not execute Apple firmware or validate the A64 electrically.

The new fixture compiled against exact pre-repair commit `1b759d0` fails at
the held RXPKTRDY assertion. The negative counterexample is retained, rather
than treating the old fixture's success as evidence of hardware preservation.
Nine focused Python tests pass, including UBSan C execution, native controller
ownership, exact-build binding rejection and freestanding ARM closure.
The actual preserved 7E18 input also builds a closed 79,280-byte ARM USB
object with fixed r9 and no unresolved symbols.

Frozen evidence is under `work/usb-ep0-hardware-flush-20261007-001/`:
`repair-freeze.json`, `focused-tests2.log`, `old-source-counterexample2.json`
and `native-build2/receipt.json`. The prior read-only receipt/draft and first
build/counterexample are retained. Root owns the full repository suite and
any later finite-watchdog COW trial. Enumeration remains unproved. If the
candidate still fails, use the bounded existing-register event trace from the
diagnosis; do not infer toggle state or manufacture ACK/completion.
