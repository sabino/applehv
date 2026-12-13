# 7E18 EP0 descriptor rejection

Read-only diagnosis, 2026-10-07. The second physical transport attempt received real USB reset and SETUP traffic but never acknowledged an IN packet. Two defects in the original adapter explain a queued response that cannot transmit and the later stock `stallBadSetupRequest` messages. The timeout, descriptor format and software speed selection are not the first repair targets.

This task read the preserved 7E18 kernel and the parent's closed capture files. It used no phone, UART descriptor, SSH, device, automount or staging access, and changed no shared implementation. The original host fixture described below models observed ABI contracts; it does not execute Apple firmware or validate electrical behavior.

## Exact firmware contract

The inspected kernel is `work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`, 7,942,144 bytes, SHA-256 `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.

| Contract | Actual 7E18 evidence |
| --- | --- |
| Control receiver | ARM `0xc0482030`: `r0=controller`, `r1=bytes`, `r2=setup-byte`, `r3=count`. A true setup copies eight bytes to controller `+0x60`. |
| Valid device request | `80 06 00 01 00 00 40 00` routes through `0xc0482130` → `0xc04800a8` → `0xc047fe68`. The adapter's call ABI and ingress predicate match this request. |
| Device response | Type 1 enters `0xc047fefc`, constructs an 18-byte USB 2.0 device descriptor with EP0 MPS 64, then sends `min(wLength,18)` at `0xc047ffa4` → `0xc047fc8c`. The device path never calls the speed hook. |
| Descriptor data | VID/PID/device release come from controller `+0xcc/+0xd0/+0xd4`, class fields from `+0xd8/+0xdc/+0xe0`, string indices from `+0xe8/+0xec/+0xf8`, and configuration count from array `+0x104`. No separate custom device-descriptor virtual method is required. |
| Control storage | Family initialization `0xc047e430` calls `IOBufferMemoryDescriptor::withCapacity(4096,3,true)` and stores it at `+0x5c`. Actual buffer vtable slots `0x80/0x9c/0xa0/0xe8/0xec` agree with the adapter's length/prepare/complete/capacity/bytes calls. Runtime length and prepare return were not captured. |
| Pre-send abort | Sender `0xc047fcd4` calls literal `0xc047fd6c=0xc047e0dc` for EP `0x80`; its gated action `0xc047e0c0` invokes hardware virtual `0x35c`. This abort occurs before submitting the new response. |
| Timeout | Sender writes outgoing timeout zero; allocator stores it at request `+0x14`. Stock lower timers use milliseconds, but the native replacement does not execute that lower body or inherit its conditional 5000 ms default. |
| Completion status | Completion `0xc047f840` accepts success with the requested actual count; it explicitly ignores cancellation `0xe0004050`, checked against literal `0xc047f8d4`. Other failed completion status reaches the stall routine at `0xc047f87c`. |

Configuration descriptors have a separate speed check at `0xc047fff8`: return 2 selects high speed. Current full-speed admission remains necessary, including rejection of unsupported type 6/7 requests; those checks do not reject the observed type 1 request.

## Original adapter defects

First, `control_setup()` establishes the newly received SETUP's phase and generation before calling the stock receiver. Stock's pre-send abort reaches original `hook_abort()` → `ahv_usb_controller_abort()` → PIO `flush(0x80)`. That flush unconditionally advances the control generation and sets `ep0_stage=IDLE`. The subsequent response may enqueue successfully, but `ep0_send()` refuses to emit it from IDLE. Existing `preserve_setup` only protects RX servicing during the earlier cancellation/clear-halt sequence; it is already false during stock dispatch and does not preserve the logical phase.

Second, original `ioreturn()` tests `(rc & 0xe0000000) == 0xe0000000` before its local-error switch. All local negative enum values satisfy that test. Cancellation `-7` therefore becomes `0xfffffff9`, bypassing the intended conversion to `0xe0004050`. When a later SETUP or reset cancels the unsent response, stock's completion exemption does not match and stock stalls. This also corrupts the intended conversion of other local errors.

The bounded UBSan host reproduction, using the current original PIO/controller/queue code and the existing original register fixture, reports:

```text
ACCEPTED_RESPONSE_BLOCKED stage=0 pending=1 fifo_writes=0 ack=0
CANCEL_STATUS_REJECTED native=fffffff9 stock_ignored=e0004050 stalls=1
SYNTHETIC_EP0_CONTRACT_REPRO_PASS
```

The fixture adds only the observed stock pre-send abort and cancellation-status admission rules. The ordinary existing fixture replied directly without the stock sender's extra abort, so it did not cover this sequence.

## Bounded next repair and acceptance

Preserve the admitted SETUP phase, held RX and logical transfer generation across the stock response sender's pre-submit abort while still flushing/cancelling genuinely old endpoint work. Real reset, new SETUP replacement, stall and teardown must continue to invalidate obsolete work and complete accepted requests exactly once. Convert the finite local error enum before preserving actual stock IOReturn values; do not classify arbitrary negative integers as stock errors using only their top three bits.

Extend the focused fixture with a stock-style pre-send abort, response replacement cancellation, real reset/stall, held OUT/no-data status, genuine ACK and failed flush. Add bounded runtime diagnostics for EP0 submit return, requested/available length, prepare status and completion status so a separate rejection is observable. Keep the nonzero-timeout and full-speed guards. Scheduling work is separate; these repairs require no speculative timer change.

One next physical candidate should demonstrate the actual 18-byte device reply, real IN ACK, subsequent descriptor traffic and laptop `lsusb` enumeration, with the parent's finite COW watchdog and complete recovery checks. Kernel setup counters or a synthetic pass alone are insufficient.

## Receipts and limits

The closed parent capture is `work/emmc-boot-20261006-001/usb-transport-run2/uart-live.raw`, 51,356 bytes, SHA-256 `3f5d21d604f4e9d14846943f6c543fd0a3b9a6bcd00448bf6ccff5b05f577232`. Its report records automatic Jumpdrive recovery, UART-reader release and no host enumeration. It reaches eight resets, twelve SETUPs and zero IN ACKs. The first SETUP poll (`n=879`) precedes the first printed stall and the second SETUP (`n=951`), consistent with a later failed cancellation completion.

Private, ignored evidence:

- `work/usb-ep0-diagnosis-20261007-001/descriptor/control-contract-receipt.json`: firmware hash, 22 numeric word assertions, 15 bounded instruction spans, descriptor/abort/completion contracts and capture provenance. SHA-256 `5b915b80c292a2cef0937666065e192a6db9d6619034d6342d2d54a067947707`.
- `descriptor/native-contract-repro.json`: exact original source hashes, generated synthetic fixture, compiler invocation and successful UBSan result. SHA-256 `e982f1ac3f4a0d0e7568ee26bc9401478a1eb1809429cb54bb5348df319b6377`.
- `timeout/receipt.json`: independent timeout call chain, 16 raw word assertions and stock millisecond proof. SHA-256 `e4773d2d133f30c8f0210b80244b3f573f84f50e4d6d480bf7f31fdc04d2bc7b`.

The retained trace has no per-request submit return or runtime control-memory length/prepare result. The two original-native failures are demonstrated, but a separate submit rejection remains unexcluded. This diagnosis does not claim that their repair alone guarantees complete enumeration or pairing. No extracted Apple code is included in this draft.
