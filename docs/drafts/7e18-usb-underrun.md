# 7E18 bulk IN underrun recovery

AHV-036, 7 October 2026. The physical bulk diagnostic reads TXCSR0x2004 on
endpoint0x83, then the existing mask0x84 guard produces IO(-5). INCOMPLETE
and TXREADY are clear, and this poll has only EP0 interrupt credit. EP2 has
just delivered20 bytes to the stock OUT sink. Software IN ownership is not
retained across the missing middle trace; this evidence does not prove a
completed IN packet or an empty software queue.

[TI SPRUGH9A Table90](https://www.ti.com/lit/ug/sprugh9a/sprugh9a.pdf)
documents UNDERRUN when an IN token arrives without TXPKTRDY. The original
driver therefore clears isolated UNDERRUN through the existing indexed WZC
write, preserving mode, ready, FIFO, stall and other status fields. INCOMPLETE
remains a strict error. No flush, invented reply, extra FIFO operation or new
retry is introduced. A failed status write still fails through the strict
backend and preserves its real first error.

Status clear supplies no completion credit. The existing current pending
packet, endpoint interrupt, cleared-ready, non-retry and non-halt conditions
still govern ACK delivery. Without the endpoint interrupt, owned bytes remain
pending; a later genuine completion is delivered once. A real completion that
coexists with a later empty-token underrun retains the same proof conditions.

The opt-in kind25 trace row distinguishes the old CSR and mask0x04 with the
actual service-write result. A zero result means status service, not a fatal
guard or packet ACK. Existing event layout and first-error retention remain.

Software fixtures reproduce the old fault and check idle, pending/real ACK,
strict write failure, INCOMPLETE and halt/retry/cancellation behavior against
the actual native backend. Build and synthetic success do not establish
physical usbmux or lockdownd acceptance. The isolated hardware trial retains
the early watchdog, finite lease, RTC recovery and RAM-only guest writes;
full protected readback remains required after it.
