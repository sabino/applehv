# 7E18 bulk failure observations

AHV-036, 7 October 2026. The RXCSR acknowledgement correction passes actual
`lsusb` enumeration and stock usbmuxd discovery. Configuration9/62 and
SET_CONFIGURATION1→0→1 complete. The connection is short:11.169ms in the
daemon journal. Pairing remains untested.

The next first error is IO(-5), row946, after the expected full-speed device
qualifier STALL. Its cached CSR0x20 describes EP0, not a bulk endpoint.
Successful register operations reset provenance to STATE; the original trace
does not identify the subsequent bulk CSR, FIFO or sink failure. No specific
endpoint, TXCSR value or error bit can be inferred from that row.

The opt-in diagnostic appends event kinds24–30 without changing ABI1's80-byte
rows,512-row head,64-row tail or immutable first error. It records existing
selected bulk CSR reads, the actual CSR/error mask at an existing guard,
actual versus expected FIFO counts, and genuine sink return codes. Endpoint
address is the low byte of aux; expected count or guard mask is aux>>8.
Unchanged benign CSR values and sink NOT_READY are suppressed. EP0's cached
CSR fields remain explicitly separate from the bulk value/reg/aux fields.

There are no added bus reads, FIFO calls, callbacks, register writes, masks,
ACKs or hot UART prints. Counter and RAM bookkeeping add diagnostic overhead.
Default-off objects and bulk protocol/MMIO signatures are compared with the
pre-edit build; synthetic faults exercise both CSR guards, short FIFO access
and sink next/out/ack failures. These are software checks, not physical USB
completion evidence.

The isolated profile retains the16-second early watchdog,120-second finite
pet lease, RTC T/F recovery and RAM-only writes. The host probe starts with
the capture so it cannot miss enumeration merely because it was launched
after the trial. Exact port, synthetic serial and build guards precede normal
local libimobiledevice commands. Full protected readback follows every boot.

The physical diagnostic identifies the next fault. Row1130 reads actual
TXCSR0x2004 for endpoint0x83; row1131 rejects mask0x84 and row1132 retains
IO(-5). UNDERRUN0x04 is set, INCOMPLETE0x80 and TXREADY are clear. This poll's
INTRTX is0x0001, so it carries no0x83 completion credit. Bulk software pending
state remains unproven because those trace state fields describe EP0 and the
middle capture has a gap. Immediately before the fault, EP2 receives20/20
bytes and its stock sink returns0. Clearing underrun must preserve ownership
and require the existing genuine interrupt/pending/ready completion proof.

Host lsusb enumerates the phone; paired native controls and daemon discovery
are retained. The EP0 reader has no metadata drops/truncation but six events
have unknown identity, so whole observation completeness is false. The local
probe runs one list command before daemon startup and performs no info/pair.
Automatic Jumpdrive recovery and UART/automount release pass; the separate
full protected readback passes12 intervals/701 staged files, unchanged
protected regions/photos and clean filesystems; automount is resumed.
