# 7E18 EP0 status and address timing

Offline diagnosis and original implementation, 2026-10-07, after physical attempt 3. USB hardware stays parked. This helper used only the parent's closed capture files, preserved firmware, current source and pinned primary references; it accessed no phone, UART descriptor, SSH, device, automount or staging path. No fourth hardware attempt or production promotion is proposed here.

The third attempt proves progress beyond the earlier response-admission failures: stock accepted two 18-byte EP0 IN descriptor responses and three zero-byte SET_ADDRESS status requests, all with timeout zero and return zero. The retained report still records no host enumeration; counters reach seven resets, five SETUPs and zero native IN ACKs. UART-reader release and automatic Jumpdrive recovery are recorded by the parent, not newly tested by this task.

## Firmware status contract

Preserved kernel SHA-256 is `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.

| Step | Exact 7E18 contract |
| --- | --- |
| SET_ADDRESS | `0xc047fb28` stores wValue at controller `+0x78`, invokes staging hook `0x364` at `0xc047fb44`, and queues zero-byte EP0 IN status through `0xc047faac`. |
| Status submission | `0xc047fb04` reaches the existing non-ISO allocator; timeout and actual-output pointer are zero. Callback descriptor `0xc0484378` contains `0xc0480d18` and zero adjustment. |
| Status completion | `0xc0480d20/0xc0480d24` require actual count zero and status zero. Only then does `0xc0480d54` invoke apply-address hook `0x368` using controller `+0x78`. |
| Status cancellation | Unlike the device-descriptor completion, this callback has no cancellation exemption. Any failed status, including genuine `0xe0004050` cancellation, tail-calls the stock stall routine at `0xc0480d68`. |
| Reset order | `0xc0481fa0` invokes EP0 IN abort before staging/applying address zero. A pending SET_ADDRESS status cancelled by reset can therefore print a stall before reset finishes. Its message is not evidence of a new descriptor-layout or timeout defect. |

No stock text changes or cancellation suppression are needed for this contract.

## ACK safety and cadence

CSR0 DATAEND is bit `0x0008`; TXPKTRDY is `0x0002`. A no-data status command can hold DATAEND without TXPKTRDY. The pinned peripheral reference refuses status completion while DATAEND remains set and applies FADDR only after the status phase completes. These are numeric/behavioral constraints, not imported source. [MUSB register definitions](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_regs.h), [MUSB peripheral EP0 handling](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_gadget_ep0.c).

The original native status predicate lacked the DATAEND check. A UBSan register fixture demonstrated that DATAEND still set plus a real latched endpoint interrupt incorrectly completed the zero-byte request and applied address 42. The repaired `STATUS_IN` predicate requires DATAEND clear in addition to a pending request, real TX interrupt, cleared TXPKTRDY and no halt. The test also verifies that DATAEND clear without an interrupt cannot complete it. This protects status ownership; it does not explain the physical run's zero-ACK count by claiming an unobserved false ACK.

There is also a concrete scheduling mismatch. Current input supervision uses `interval_deadline(40,1000000)`, so USB polling waits at least 40 ms plus callback work. The pinned host path waits 10 ms after SET_ADDRESS before requesting descriptors at the assigned address. Deferred native FADDR application cannot be guaranteed within that interval from the button cadence. The host's `read/all` failure occurs after that phase; it establishes neither accepted complete bytes nor correct device address. The actual host kernel was not established as this reference version. [Pinned Linux host enumeration](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/core/hub.c).

A bounded logical host fixture shows address zero at the 10 ms host request when the next poll is at 40 ms; servicing the genuine synthetic status event at 1 ms applies address 42 beforehand. Another fixture coalesces a completed descriptor packet with a later reset and produces zero native ACKs because reset deliberately discards obsolete latches. These are possible sequences, not recovered physical bus timing. The Sunxi reference likewise reads and acknowledges real endpoint latches and resets FADDR to zero. [Sunxi IRQ handling](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c).

## Opt-in original timer wrapper

Parent-authorized edits are limited to:

- `platform/native/pinephone-xnu-usb/musb_pio.c` and `tests/usb_musb_pio_test.c`: real DATAEND-clear status predicate and counterexample coverage.
- `platform/native/pinephone-xnu-usb/native_transport_trial.c`: compile-time diagnostic selection `AHV_USB_TRIAL_NATIVE_TIMER=1`.
- New `tests/usb_transport_trial_test.c` and `tests/test_usb_transport_trial.py`: wrapper fault/lifetime fixtures and complete ARM closure proof.

The opt-in wrapper starts the already implemented exact-build native timer only after real transport/publication start. It verifies the timer's guarded/owned/attached/armed/reference postconditions, requests the existing 1 ms one-shot and reads cadence/error statistics under the same retained family gate. The old 40 ms callback supervises the finite 80-second trial and no longer performs a duplicate PIO poll. No input, clock, initializer, timer implementation or shared build-tool change is required.

Cleanup cancels/disables/removes the timer before stopping transport. A deliberate BUSY result after confirmed detach preserves creator/owner/loop references until reset; an actual cleanup error or still-live source leaves transport resources untouched. No code reports those references released or treats cancellation as a worker join. The outer finite trial watchdog/RTC/COW policy remains the parent's requirement. The implementation and its static lifetime limits are in [the native timer draft](7e18-usb-poll-timer-abi.md).

The compiled fault suite and root review of the exact opt-in module pass. A later authorized hardware window must first measure genuine callback intervals/durations and per-event CSR0/INTRTX/FADDR observations. A 1 ms request is not guaranteed cadence; no new physical ACK, address application, enumeration or pairing is claimed. Timing and coalesced-event handling remain candidates until those observations exist.

## Verification receipts

Seven affected unittest methods pass: the PIO fixture, twelve wrapper scenarios, forty-six timer scenarios, twenty-three native-parent scenarios and three ARM closure checks. `git diff --check` passes. The exact preserved-kernel opt-in module has no undefined imports, occupies 60,288 bytes within `0xc0860000..0xc0880000`, and has SHA-256 `8cf79ebdea1d6b282691477a9114dd0c94bcd71a00c3e4559a18a2ef6c4ca0e9`.

The root's combined `make test` also passes 65 CTests and 741 Python tests with zero skips. Its actual log is `work/usb-device-unattended-20261007-001/make-test-status-timing1.log` (153,949 bytes, SHA-256 `f15ab98bbe4f86436470186a3a4dcd0f09dbe247706532d7097ccbf5ca07ebb0`). This is software validation; the opt-in timer and status repair have not run on the phone, and USB hardware remains parked. [Validation followup](../../validation/pinephone-usb-ep0-2026-10-07.json).

With the diagnostic macro absent, the trial ARM object remains byte-identical to commit `6471331` (SHA-256 `db1d2dce04fec306caee7b3a15008a67de2a505a6c3fa8713f98e5c021a4c0d5`). All 54 files from the frozen three daily-production directories retain their exact hashes. The PIO safety repair changes newly built USB modules; accepted profile files were not rebuilt or edited.

All detailed evidence stays in ignored `work/usb-ep0-status-20261007-001`:

| Receipt | SHA-256 |
| --- | --- |
| `status-contract-receipt.json` — six firmware word guards, five bounded instruction spans, closed capture provenance, public-source hashes | `b95f408653ad858f924f49530fd5266d767a2da70fd0b1f9a811c8c666f3f8a5` |
| `native/changes-receipt.json` — before/after safety reproduction, logical timing/coalescence fixtures, default-byte and frozen-profile proof | `bd50b212ddd21f348c1e4dc7a2caee2ccd8a7aac371fe0de28d2f1996dffe3ae` |
| `actual-build.json` — exact preserved-kernel original module and explicit timer macro | `fbb661949914fac4f17d05a6d767b30c3aacd5f569d4a2ccee208a1cc42b904f` |
| `focused-tests.json` — affected check command and result | `87de32a7b08719ba565883756418cba17bcecdb03df92c5188965ce3ce0e3c99` |

The closed attempt-3 UART is 49,127 bytes with SHA-256 `df98e53c52dbcde2ffa0e8eada595440277f7be91434295662e314fe70651428`. The capture does not record each IRQ's CSR0, physical FADDR or bus packet bytes. UART arrival times are buffered observations, not exact guest scheduler timestamps. No firmware, derived binary or extracted Apple code is included in this draft; the root reviewed the source edits and they are ready for the root commit.
