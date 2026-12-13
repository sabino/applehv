# Physical nonsecure timer and early kernel prerequisites

Later checkpoint: [chapter72](72-pinephone-bounded-kernel-entry.md) adds the NS
XNU clock adapter, QEMU console journal and first physical kernel-entry attempt.
The results below describe the preceding timer prerequisite.

AHV-024 remains in progress. This checkpoint verifies the hardware interrupt
path and removes the measured early UART initializer fault in a private QEMU
run. It does not run XNU on the phone or replace XNU's clock adapter yet.

## Verified hardware path

The original A32 program in `platform/baremetal/pinephone-a32-ns-timer` uses
the existing reviewed display descriptor, scanout, SRAM journal and EL2
handoff. It installs its own IRQ vector and banked stack, then programs CNTP
for three quarter-second intervals. It receives and acknowledges actual GIC
interrupt ID 30, retires both architectural timer sources and parks with
interrupts masked. Screen text is followed by the external watchdog reset;
the probe itself does not call FEL.

At EL3, the shared helper reads the CPU-banked GICD_IGROUPR0 and ORs only
bits 27/30, assigning NuttX's CNTV timer and the nonsecure physical timer to
Group 1. It preserves other group assignments and sets the secure PMR bit7
to permit nonsecure priority-mask access. It enables no interrupts there.
The EL2 handoff masks/disables CNTV and CNTP and disables their PPIs before
the next EL1 context can unmask IRQ. NuttX patch 0018 invokes this helper and
records secure readback. The probe configures only the nonsecure GIC view.

This follows the [Arm GICv2 architecture specification](https://documentation-service.arm.com/static/5f8ff21df86e16515cdbfafe),
sections 3.6.3, 4.2.1 and 4.3.4: nonsecure software cannot assign interrupt
groups, and secure PMR state constrains access to its nonsecure view.
The pinned NuttX sources select CNTV/PPI 27; the pinned U-Boot secure GIC
initializer also establishes nonsecure PMR access. The change is confined
to the current CPU; secondary-core startup is not implemented.

Physical run 018 executes Image SHA-256
`463f5cc529994aec91e2c4ca345dfb2ea5c682960c228b3d6159d6158d9458de`.

| Observation | Measured value |
| --- | --- |
| Secure group register before → after | `0x00000000` → `0x48000000` |
| Secure PMR before → after | `0xf0` → `0xf0` |
| A32 entry | SVC, A/I/F masked; MMU and D-cache off |
| Counter frequency | 24,000,000 Hz |
| CNTP/CNTV control at entry and after completion | `2` / `2` (disabled and masked) |
| NS enable readback | `0x40000000` (PPI 30) |
| Actual interrupt acknowledgements | 30, 30, 30 |
| Completion count / unexpected IRQs | 3 / 0 |
| Counter elapsed | `0x112abf6` ticks, approximately 0.7504s |
| Journal | 210 committed records; no missing/torn records; final stage 94 |
| Recovery | FEL at 16.910s, saved SRAM restored, camera exits 0 |

Vimzo frame 059 shows the timer diagnostic and pass status on the real panel.
Its text is overexposed, so the exact interrupt values come from the retained
journal. The phone is left in FEL (USB port `3-1.2`, observed device 003:032).
No SD or eMMC sectors were written. The existing physical display initialization
and reserved framebuffer remain in use.

## QEMU now exercises the security boundary

Two fixes in the partial PinePhone machine were necessary:

1. With security enabled, virt's secure UART consumes serial backend 1. The
   PinePhone UART now uses backend 2 in that mode, retaining backend 1 when
   security is disabled. Both startup modes are checked.
2. Virt's secure flash region hid the low A64 GIC addresses from EL3. The
   secure memory view now aliases the same GIC distributor/CPU-interface
   regions as the normal view. Security attributes reach the real QEMU GIC;
   register behavior is not replaced with success values.

Patches 0023/0024 preserve these changes. The vendor source is recorded at
`5c8020ef6e6a5b1e25b1348f7dbfc51700cf33c9`.

The original test starts at reset EL3 with `secure=on`, enters nonsecure EL2,
then uses the shared monitor to enter A32 EL1. Run
`work/a32-ns-timer-qemu-004` passes both cases:

- Positive: three ID 30 IRQs, stage 94, masked/disabled timers afterward.
- Negative: clear only PPI 30's Group 1 assignment at EL3, retaining PMR access
  and PPI 27 setup. The identical A32 payload receives zero IRQs and times out
  after two counter seconds with stage 95. This isolates interrupt grouping.

Earlier run 003 omitted the whole helper, so it also omitted PMR setup; it is
retained as an earlier, less specific control. Run 002 exposed the missing
secure alias, and run 001 lacked the contract machine's required DTB.

```sh
python3 scripts/run_pinephone_ns_timer.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --out work/a32-ns-timer-qemu-next
```

The journal checker requires the complete IRQ sequence, correct ID and count,
retired timer controls and bounded elapsed counter time. It rejects torn
records and requires an explicit option to skip physical initializer records.
The prior display-only handoff still passes its four QEMU cases after timer
retirement was added to the monitor.

## Early UART correction and next XNU work

The private bounded kernel stage still selected the original Samsung serial
initializer even though output callbacks used the A64 UART. Its initialization
wrote the legacy divisor value `0x10019` to A64 UART0+`0x28`. The private stage
now supplies an original no-op initializer in that one dispatch slot, retaining
already initialized UART hardware and the working output callbacks.

`work/native-console-720-uart-init-run-002` records zero such unimplemented
writes, readable early Darwin/iBoot text, the expected parked console guard,
unchanged input hashes and no virtual SD. No firmware-derived modification is
tracked in the public source. Later calls to the old divisor slot remain
unverified; this is an early-console correction, not a complete serial driver.

Next, adapt the legacy kernel's clock callbacks and saved-context ABI to the
verified nonsecure IRQ route. The existing Group 0/FIQ adapter remains the
QEMU reference and is unsuitable for physical entry as it stands. Then validate
that real XNU reaches the bounded console stop with security enabled, before
preloading it on the phone. The FEL loader also needs reviewed multiple-blob
ranges/hashes. Physical XNU, storage, touch and applications remain open.

## Build and evidence

From the reviewed NuttX checkout with patches 0001–0017, apply patch 0018,
copy the updated `monitor.S` to its existing `ahv_el2_hvc_monitor.S` location,
and replace the generated payload C array using this builder's output:

```sh
python3 scripts/build_pinephone_a32_display_handoff.py \
  --timer-probe --out work/a32-ns-timer-payload-next
```

Use the existing hash-checking payload generator and NuttX Image checker from
[the display build recipe](64-pinephone-nuttx-lcd-build.md), preserving the
previous artifacts. The observed timer payload is 5296 bytes, SHA-256
`91ffb8f73c2cb73f224c464cf57da60c9af27bc67412e1250c94cbe09771077a`.
The physical Image is 5,998,368 bytes, with a `0x5b9000` header extent.
The existing bounded FEL upload and guarded journal runner execute this
RAM-only diagnostic; nothing here is an eMMC image.

All 18 NuttX patches apply sequentially to the pinned source. The source tests,
physical and QEMU journals, build checker and private UART evidence are indexed
by hash in [the compact evidence record](../validation/pinephone-nonsecure-timer.json).

Final verification passes 13 CTests and 269 Python tests, source-pin verification,
repository audit and whitespace checks.
