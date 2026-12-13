# 7E18 EP0: next fault discriminator

Read-only inspection for AHV-036, 7 October 2026. The owner has reopened USB as
the main goal. This draft inspects the current original code, pinned primary
references and the already closed physical capture. It performs no phone,
UART, host capture, build or implementation work. GPL references establish
hardware semantics only; no implementation is copied or translated.

The first descriptor already gets a **ServicedRxPktRdy write before the IN FIFO
stores**. The missing observation is whether RXPKTRDY actually clears before
those stores. No exact first wire fault is established yet. CSR0 access width,
indexed selection and the first descriptor's final TxPktRdy/DataEnd command
match the checked primary contracts. MUSB's CPU interrupt is currently
unconnected.

## Exact retained evidence

The closed physical source is
`work/emmc-boot-20261006-001/usb-trace-run1/uart-live.raw`, SHA-256
`844437ba77e5754278289a30bb2085235217b6fafb13afb1e613bc7cc1b961f3`.
The selected module and USB payload are respectively
`9f547fae5533f572862b6d76874271baba35c35329e643b9bcda3ea4fbf1d63d`
and `b4e3f916b6338722afe87fc6850a75ded9a999c8a336f60bcce2ebd1aade3182`.
The earlier [physical decode](7e18-usb-ep0-physical-trace-run1.md) remains the
measured 192-event/9-overflow result, with three resets, three SETUPs and zero
IN ACKs. This inspection freshly verified 26 source/artifact hashes, including
the selected payloads and primary references, in
`work/usb-ep0-next-fault-20261007-001/receipt.json`, SHA-256
`5bced022c5bba9d0a1e3bc16824790fcf8b6ba1f40a7c2d0493d7b6b677b6ecc`.

The first `GET_DESCRIPTOR(Device, wLength=64)` boundary is:

| Retained sequence | Actual operation |
| --- | --- |
| 89–90 | Successful fresh CSR0 read `0x0001`; held-SETUP guard succeeds. |
| 92 | Stock control dispatch returns success. |
| 93 | 16-bit CSR0 command `0x0044`: service RX plus preserve SENTSTALL. |
| 94–95 | Real stock IN request yields 18 bytes; native FIFO store returns 18/18. |
| 96–97 | 16-bit CSR0 command `0x000e`: TX-ready plus DATAEND plus preserve SENTSTALL. |
| 98 onward | The next poll sees bus reset, zero TX interrupt; reset cancellation runs first. |

At 24 MHz, the service-write record precedes the FIFO-store exit record by
12.125 microseconds. That interval and the transport's `dsb sy` ordering prove
an issued command before the FIFO stores. They do not prove a completed
controller mode switch. The CSR fields attached to sequences 93–97 are cached
from sequence 89; they are not readbacks. Retained numeric rows and timing are
in `first-descriptor-boundary.json` under the receipt directory.

## Control-IN sequence

TI's MUSB controller guide describes reading and decoding the eight-byte
SETUP, servicing RX, loading the IN FIFO, then asserting TX-ready. The last or
short packet also asserts DATAEND. Hardware chooses the FIFO direction;
successful transmission clears TX-ready and generates EP0 interrupt. This is
a generic MUSB semantic reference, not the A64 register layout. The URL named
`sprufm9f.pdf` currently serves revision **SPRUFM9H**, July 2010, sections
2.7.1.1.3–1.1.5, printed pages 24–26.
[TI MUSB guide](https://www.ti.com/lit/ug/sprufm9f/sprufm9f.pdf).

The pinned Linux v6.12 peripheral implementation additionally waits for a
fresh RXPKTRDY-clear observation after the service command, before the first
IN FIFO load. Its `musb_read_setup` lines 611–617 expose that mode-switch
boundary; `ep0_txstate` lines 534–565 expose FIFO load followed by TX-ready and
final DATAEND. These are reference observations, not code to import.
[Versioned primary reference](https://github.com/torvalds/linux/blob/v6.12/drivers/usb/musb/musb_gadget_ep0.c#L611).

Our [control_setup](../../platform/native/pinephone-xnu-usb/musb_pio.c)
lines 517–546 deliberately holds SETUP during stock cancellation/dispatch,
then services it. `ep0_send` lines 611–622 subsequently loads the FIFO and
sends. It performs no fresh CSR0 read confirming RX clear at that boundary.
This is a **confirmed sequence difference**, with unproven physical effect.
The current strict held-SETUP cancellation guards cannot simply be retained
unchanged if servicing is moved ahead of the stock callback: those guards
require hardware RX-ready. Preserve the authentic stock pre-submit abort and
once-only queue retirement semantics when testing any original repair.

The correct smallest addition is a bounded service-completion observation:
actual selected CSR0, INDEX and counter before any first IN store, with a real
error/retained ownership if the bit cannot clear. Use a finite deadline and
generation/cancellation checks; never an unbounded borrowed reference loop.
Separately record the immediate post-send CSR0 and the pre-cancellation CSR0
at a reset observation. Reading INTR latches twice is destructive to evidence;
reuse the one actual latch sample rather than adding a competing reader.

The existing final-IN decision is correct for the observed 18-byte answer to
64 requested bytes: it sends TX-ready and DATAEND together. SENTSTALL bit
`0x0004` in a CSR command preserves a write-zero-clear flag; it does not request
a stall. SENDSTALL is `0x0020`. The recorded no-data SET_ADDRESS command
`0x004c` likewise services RX and sets DATAEND without TX-ready; it must not be
rewritten as a data-IN packet. Address application must still wait for the
genuine completed status handshake.
[Pinned CSR0 definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/usb/musb/musb_regs.h).

## Allwinner access and glue checks

| Field | Current original access | Primary comparison |
| --- | --- | --- |
| EP selector | Byte at `base+0x42`; select zero, restore previous INDEX. | Matches sunxi indexed-EP layout. |
| CSR0 | Halfword at `base+0x82`, inside indexed EP window `+0x80`. | Matches sunxi readw/writew; no confirmed width fault. |
| EP0 FIFO | Fixed port `base+0x00`; the 18-byte answer uses four word stores and one halfword store. | Matches generic MUSB PIO port semantics and sunxi `4*ep` offset. |
| COUNT0 | Current halfword at `base+0x88`; reference EP0 consumes its low byte. | SETUP measured eight bytes; no observed count fault. Reserved upper byte must not become capacity evidence. |
| Endpoint type/interval | Bytes at `+0x8c..+0x8f`. | Includes sunxi's two-byte hole. |
| CONFIGDATA | Not accessed by the current transport. | A64 DTS chooses A33-compatible MUSB; its reference glue substitutes configured capabilities because CONFIGDATA is absent. A read at `+0xc0` must not be used as an A64 capability gate. |

The exact original accesses are in `musb_pio.c` lines 9–21/202–220 and
`native_transport.c` lines 142–159/218–277. The pinned sunxi source locates the
layout and access rules at lines 387–407/415–599; A33 configuration is declared
at 824–828 and selected at 843–849. [Sunxi primary source](https://github.com/torvalds/linux/blob/v6.12/drivers/usb/musb/sunxi.c),
[A64 DTS](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi#L611).

The existing PHY lease has the documented device-high ID/VBUS forcing,
DP/DM and ID pullups, MUSB route bit and A64 SIDDQ clearing. Current physical
report samples are ISCR `0x40000000 → 0x4303f000`, route `1 → 1`, PMU0 HCI PHY
control `2 → 0`, controller POWER `0`, DEVCTL `0x98`. Thus the measured DEVCTL
is B-device with valid VBUS, not host/session adoption. The serial initializer
issues the documented A64 calibration/amplitude/disconnect transactions;
its successful command-port readback does not measure hidden analog state.
[PHY primary source](https://github.com/torvalds/linux/blob/v6.12/drivers/phy/allwinner/phy-sun4i-usb.c),
[lease contract](usb-phy0-lease.md).

No inspected width/glue fact establishes the first wire failure. The USB
overview in the retained A64 manual has no EP0/ISCR register table. A future
glue discriminator, only if these EP0 observations succeed, is read-only
verification of the separate PMU0 passby word `0x01c1a800`: the Linux peripheral
route disables its host passby fields, whereas our lease owns only SIDDQ in
`0x01c1a810`. Its state was not recorded in this capture. Do not confuse these
two words or normalize unknown host fields as an assumed repair.

## Host/device capture and stopping condition

Capture usbmon on the actual laptop bus before soft-connect, retain matching
GET_DESCRIPTOR submit/completion records with setup bytes, requested length,
actual length, status, returned descriptor bytes and timestamps, plus the
contemporaneous host controller log. USBmon observes URBs; it does **not**
expose individual IN tokens, NAK retries or wire CRCs. A zero-byte `-71`
completion narrows the host failure, but does not identify a precise packet
fault by itself. For success, the host must accept the descriptor and enumerate
the stock device; FIFO stores and send commands remain insufficient.
[Official usbmon contract](https://docs.kernel.org/usb/usbmon.html).

Grow the optional first-event trace so FIRST_ERROR and the last dispatched
abort are retained. The former 192 records lost nine events. A 512-record
80-byte ring costs 40,992 bytes including its existing header, 25,600 bytes
more than before. If other layout bytes remain identical, the former 80,793
byte payload would become about 106,393 bytes inside the 128 KiB slot. A real
build/section end and loader guard must verify this estimate. Record count,
attempted and overflow; never reconstruct dropped events as observations.

| Combined observation | First justified conclusion |
| --- | --- |
| RX remains ready at bounded pre-FIFO read; host descriptor fails. | Exact device service-completion failure before IN FIFO load. |
| RX clears; TX-ready never reads back after the actual send. | Exact selected CSR0 TX admission/readback failure; retain access-width/INDEX/result. |
| RX clears; TX-ready is set, then host completion succeeds with authentic bytes. | Real descriptor transfer; continue host enumeration gate. |
| RX clears and TX-ready sets, but host completion fails without device ACK. | Wire/host-progress boundary remains; compare latency and controller status rather than claiming a specific PHY fault. |
| Expanded trace FIRST_ERROR rejects measured third-dispatch CSR0 DATAEND. | Exact later device guard failure, distinct from the first descriptor's unexplained transfer failure. |

## Interrupt-driven EP0

MUSB has level-high **SPI 71 / absolute GIC ID 103** in the pinned A64 DTS.
Peripheral interrupt masks are already enabled. The actual selected 7E18
module dispatcher at `0xc080036c` admits only timer PPI 30 and SGI 1; its
unchanged routing prefix and unexpected footer are freshly byte-matched to
the retained timer6 build. ID 103 currently goes to the unexpected WFE path.
`loaded-irq-guard.json` records those spans. The older original IOKit GIC
provider admits only 4A102 MMC2 ID 94; it is not a working 7E18 USB IRQ provider.

The present [timer adapter](7e18-usb-poll-timer-abi.md) owns a normal-thread
action gated by the same retained family loop. Measured requested 1 ms
callbacks include gaps up to 110.402 ms. Latency is therefore real but is not
yet the established descriptor fault.

If host/device evidence puts latency first, connect an original bounded IRQ
front half and an exact-build event source on that same loop. The hard IRQ
must never enter stock sinks, blocking gates, RSB cable checks or the current
full transport poll. Safest first front half: mask this level, snapshot/queue
its existing non-indexed latches with a timestamp, acknowledge only the
recorded hardware sources, retire the **full IAR**, then wake gated work.
The normal-thread back half owns all INDEX/FIFO/CSR0 accesses and stock queue
callbacks. It processes recorded latches once, samples later arrivals before
unmasking, and reschedules real software work when a response is queued after
the SETUP IRQ. A timer may remain solely as a bounded fallback, under the same
serialization. Do not let both paths consume hardware latches or acknowledge
the same transfer twice.

Before unmasking ID 103, verify live distributor capability/group/CPU target,
level configuration, exact dispatcher binding and the event-source wake ABI.
Keep owner/module/mapping/leases alive across dispatched work; shutdown masks
the SPI first and retains them when drain is not proven. This requires a
truthful synthetic IRQ/queue test, then a finite guarded physical capture;
merely changing the GIC enable bit would currently hang the kernel.

No new build, tests or physical execution occurred for this draft. Root owns
the next host/device capture, original implementation, source tests, guarded
staging and protected-region recovery.
