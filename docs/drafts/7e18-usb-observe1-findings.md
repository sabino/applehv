# 7E18 USB observe1: initial descriptor works; address commit is missing

The laptop received the stock device descriptor: GET_DESCRIPTOR(device,
`wLength=64`) completed with status 0, actual 18 bytes, payload
`1201000200000040ac059012010001020301`, in 15.848 ms. The diagnostic confirms
SERVICE_RX cleared RXPKTRDY before FIFO 18, and TXPKTRDY+DATAEND were set on
selected EP0. Initial EP0 IN ordering, FIFO delivery and descriptor contents
therefore work in this physical run. The phone did **not** enumerate fully.

The first failing boundary supported by the combined evidence is the
SET_ADDRESS status-IN → FADDR commit: address41 is staged but the adapter never
applies it before the next reset; the laptop then reports descriptor read/all
error -71. The underlying wire/interrupt timing cause is not yet proved.
The later held-SETUP rejection is a separate, accurately detected software
failure and should not be suppressed.

## Evidence and completeness

Source: `work/emmc-boot-20261006-001/usb-observe-run1/` (`uart-live.raw`,
`usbmon.jsonl`, `report.json`, `timeline.jsonl`). Parsed original rows and
hashes: `work/usb-ep0-observe1-findings-20261007-001/{rows.json,receipt.json}`.
The profile/build pins are in
`work/usb-ep0-host-evidence-20261007-001/observe1-build-receipt.json`.
This analysis performs no hardware access, storage verification, code changes
or installation. Root owns recovery/protected-region verification.

The device dump is complete: ABI 1, row 80 B, object 40,992 B, capacity 512,
count=attempted=216, overflow 0, frozen 1, one BEGIN/END, contiguous sequences 1–216
and strictly increasing 24 MHz counter timestamps. All 21 new snapshot rows have
valid values and result0; every selected INDEX read returns0. The prior
192-row capacity would have lost the final 24 events, including the first error.

Host capture retains four complete control-URB pairs, with no ring drops,
queued remainder, pairing faults, payload truncation, missing IN data, kernel
sequence gaps or observed wall-clock step. However, its summary correctly says
`observation_complete=false`: six events were withheld as `no_target_epoch`.
The entire host window is **not lossless**, and the missing addressed-descriptor
URBs cannot be reconstructed from the retained JSON.

## Original device sequence

| Rows | Observation |
| --- | --- |
|35–54|First real reset; fresh selected CSR0=0 before stock cancellation.|
|69|Saved SETUP `8006000100004000`: device descriptor64 at address0; cancellation advances control generation 3→6.|
|88–90|CSR0 write16 `0x44`, then fresh INDEX read8=0 and CSR0 read16=0. SERVICE_RX is complete before the first IN FIFO load.|
|91–96|Stock queue offers18, FIFO copies18/18, CSR0 write16 `0x0e`, fresh selected CSR0=`0x000a` (TXPKTRDY+DATAEND), send returns0.|
|97–120|Next PIO poll sees INTRUSB=`0x0c`, INTRTX=0; reset-entry CSR0=0. Reset cancels the pending descriptor without inventing ACK.|
|136–154|Saved SETUP `0005290000000000`: SET_ADDRESS 41. Generation 7→10, pending address 41/current 0. Status-IN command=`0x4c` (SERVICE_RX+DATAEND plus SENTSTALL preservation); zero FIFO bytes, packet pending.|
|155–181|16.277 ms after status command, reset-entry CSR0=0 and INTRTX=0 while address remains0/41. No status ACK or nonzero address application occurred. Reset cancels status; stock cancellation emits CSR0=`0x68`, leaving STALL+DATAEND (`0x28`).|
|194–216|Next saved GET_DESCRIPTOR64 arrives with CSR0=`0x0009` (RXPKTRDY+DATAEND). Generation 13→16. Held-SETUP guard rejects this state at 210; first error -5 is recorded at 211. SERVICE_RX afterward clears RXPKTRDY but leaves DATAEND (`0x0008`); next_in returns-4 with the original error retained.|

There are no ACK_EXIT rows, no ADDRESS_APPLY41 and no nonzero FADDR writes in
the full216-row trace. FADDR writes/readbacks are zero at prepare/reset only.
The successful host descriptor URB proves the data was received, but does not
replace the driver's missing completion observation or identify an individual
wire-stage ACK. Stock request generations remain visible across each reset;
old pending packets are canceled rather than credited to a new generation.

First SETUP→SERVICE_RX takes12.514 ms; SERVICE_RX→FIFO 18 is 16.583 µs;
FIFO 18→TX command9.458 µs; TX→fresh CSR4.917 µs. First TX→reset-entry CSR is4.576 ms.
SET_ADDRESS SETUP→status command takes6.690 ms. The timer requested 1 ms, but its
terminal histogram reports 1048/9156 intervals ≥5 ms, maximum 105.197 ms, and
maximum poll 19.587 ms. Timing is a plausible contributor; this does not prove
which completion interrupt was missed.

## Host correlation limits and first fault

The retained default-address device-descriptor pairs are status 0/18 bytes,
then status -71/0 bytes with durations 9.110 ms, 0.104 ms and 0.109 ms. Kernel messages
show device 113, then read/all error -71, then device 114. In the primary Linux
hub sequence, read/all happens after successful address setup. xHCI chooses a
wire address separately from Linux's device number, so device SET_ADDRESS 41
versus kernel number 113 is expected to be possible, not evidence of corrupted
SETUP. See [hub.c](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/core/hub.c)
(`hub_set_address`, `hub_port_init`) and
[xhci.c](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/host/xhci.c)
(`xhci_setup_device`, `udev->devaddr`).

The reader's exact epoch attribution is unsafe in this run. Its four kmsg
records have receipt CLOCK_MONOTONIC minus kernel timestamp differences of
4.085709–4.085877 s. Consequently, even the successful first address0 request is
labeled attempt 114; its submission is actually within 44 µs of the receipt of
the device 113 announcement. Primary Linux uses `local_clock()` for printk
records and `ktime_get_real_ts64()` for binary usbmon, not one shared clock.
See [printk.c](https://raw.githubusercontent.com/torvalds/linux/v6.12/kernel/printk/printk.c)
and [mon_bin.c](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/mon/mon_bin.c).
A fixed 4.085 s retrospective shift would be an inference, not a measured clock
calibration; it cannot recover the six discarded events. Do not claim exact
per-attempt timestamps or whole-window attribution from these records.

The evidence supports **missing native address commit after SET_ADDRESS** as
our first incorrect state transition, with the host's next full-descriptor
read failing. It does not prove a NAK, CRC, individual status ACK, lost IRQ or
precise host-addressed data-stage result. Next discriminate status-IN CSR/latch
completion and FADDR admission promptly, and correct host clock-domain epoch
tracking before relying on addressed URB attribution. Preserve the current
held-SETUP failure guard. An IRQ-driven observation/normal-workloop handoff
should retain sole latch ownership and existing generation/serialization rules.

The terminal report says watchdog recovery reached Jumpdrive automatically,
with no panic and all capture processes released. Hardware enumeration remains
unaccepted; this draft makes no protected-region or photo-preservation claim.
