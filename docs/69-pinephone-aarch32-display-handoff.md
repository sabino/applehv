# Physical display handoff to AArch32

## Scope

AHV-022 preserves the already initialized PinePhone LCD while an original,
standalone AArch32 program takes over the CPU and writes the same framebuffer.
This establishes a prerequisite for the native XNU path. It does not run Apple
code, use a filesystem, implement touch, or validate applications.

The initialization payload is pinned NuttX with the existing reviewed LCD
patches. A small original EL2 monitor is installed before NuttX enters AArch64
EL1. After display setup and diagnostic text, NuttX copies the original A32
sentinel and a versioned descriptor into reserved RAM, publishes cache writes,
and invokes a one-way HVC. The monitor validates the request, disables the EL1
MMU and caches, selects AArch32, and enters masked SVC mode. The sentinel sets
its own stack/vector base, checks the CPU state and descriptor, then renders
text with the portable console. The display engine continues scanning without
being reset or reinitialized.

The ranges and results below record AHV-022. The current monitor now requires
the separately reserved scanout at `0x47c00000`; see [AHV-023](70-pinephone-native-scanout.md)
for the updated physical run and memory contract.

## Memory and ownership

| Region | Address / extent |
| --- | --- |
| NuttX image and allocator | `0x40000000..0x42ffffff` (48 MiB configuration) |
| A32 original payload reservation | `0x43000000..0x4300ffff` |
| A32 SVC stack | `0x430f0000..0x430fffff` |
| AHFB v1 descriptor | `0x43200000`, 4 KiB reservation, 64-byte record |
| Retained boot journal | `0x12000`, 4 KiB SRAM A1 |
| Scanout | NuttX-linked framebuffer, 720 × 1440, stride 2880, XRGB8888 |

The NuttX heap is reduced to 48 MiB; its fixed 128 MiB RAM mapping still covers
the reserved payload, stack and descriptor. Scanout is obtained from the linked
image, not guessed. This same-image BSS buffer must be separately reserved or
relocated before loading XNU: the current demonstration is not a general loader.

The monitor only accepts HVC immediate `0x4846` from EL1h, the fixed descriptor
address, AHFB v1, the reviewed geometry and nonoverlapping reserved ranges. It
preserves AArch64 EL2, selects AArch32 EL1 with HCR.RW=0, uses SPSR `0x1d3`, and
leaves IRQ/FIQ/abort masks set. The sentinel is single-core and does not service
interrupts. Watchdog recovery remains external to it.

## QEMU validation

`run_pinephone_a32_display_handoff.py` builds the exact monitor and sentinel
sources with a small original EL2/EL1 harness. The partial PinePhone machine now
models the real 32 KiB SRAM A1 address range, overriding QEMU virt's low flash
window. The memory-map source is the [Allwinner A64 User Manual, section 3.1,
page 73](https://files.pine64.org/doc/datasheet/pine64/Allwinner_A64_User_Manual_V1.0.pdf).
This RAM model makes the physical journal address usable; it does not model
BootROM, FEL, reset retention, DSI or the panel.

```sh
python3 scripts/run_pinephone_a32_display_handoff.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --out work/a32-display-handoff-qemu-next
python3 scripts/check_pinephone_sram.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64
```

Each run uses a new directory and retains the original images, hashes, journal,
CPU registers and framebuffer pixels. The valid request must reach A32 stage
83 and draw text. Invalid HVC and descriptor-version controls must remain at
EL2 without modifying pixels or the seed journal. The harness starts EL1 with
its MMU off, so it does not validate the physical NuttX cache transition.

Initial tests exposed and fixed an incorrect RAM-region owner in the QEMU
integration and a base-plus-base calculation in the monitor's allocation bound.
Failed captures are retained in `work/a32-display-handoff-qemu-001` and `-002`.
The corrected first passing CPU run is `work/a32-display-handoff-qemu-003`.
Run004 tightens the journal/register/pixel assertions. The later spaced-text
payload passes runs005b and006. Run005 exposed a checker-coordinate mistake
(FRAME 02 is at y192, not y224), with stage83 already reached; its evidence is
preserved. No handoff ABI or monitor change was needed for the text refinement.

## Physical execution

The reviewed interrupt-masked Image was executed in physical run015. Its
SHA-256 is `daf09dee5410be9b2f0f8f86489f2ed55e80c9f8cc84889ad11b622b1b338459`.
The retained journal contains stages 73 → 80 → 81 → 82 → 83, CPSR `0x1d3`,
descriptor status zero and completed-draw statuses 1 and 2. All 147 records
are committed with no missing or torn slots. Watchdog recovery to FEL completed
in 16.929 seconds, then the saved SRAM page was restored and read back.
Camera frame035 shows the NuttX status display; frame059 shows the replacement
A32 text at the top of the panel. The tightly spaced white A32 text is
overexposed in this camera view, so a spacing/contrast refinement follows.
This confirms physical CPU handoff and continued scanout, not Apple execution.

Physical run016 repeats the handoff with scale4, blank-line spacing and the
previously readable console colors. Image SHA-256:
`0129fa47bd9c0492b6e81d43bd2f951b511e867a3f94f95e8efcee4074b318e6`.
Vimzo frame059 clearly shows **AARCH32 DISPLAY HANDOFF**, **SVC IRQ/FIQ MASKED**,
**FRAME 01** and **FRAME 02**. The journal again contains all 147 committed
records through stage83, with CPSR `0x1d3` and completed-draw statuses 1/2.
Recovery took 16.928 seconds; the phone returned to FEL and the saved SRAM page
was restored. No SD/eMMC sectors were written. The phone is left in FEL and
all test QEMU/camera processes have exited.

The final source passes 12 CTests and 262 Python tests. All16 NuttX patches
apply in sequence to the recorded upstream pin; the QEMU source tree matches
the recorded 22-patch integration. [Evidence index](../validation/pinephone-aarch32-display-handoff.json).


Use the existing
chunked uploader and guarded journal runner from [the FEL procedure](63-pinephone-fel-iteration.md),
with the exact new artifact hash, SRAM address `0x12000`, and Vimzo `/dev/video10`.
Read the journal after watchdog recovery and before running SPL again.
No SD or eMMC sectors are written by these runners.

## Next acceptance gate

With physical A32 text verified, define the XNU loader memory layout and
scanout reservation, preserve this display initialization, and attach the native
console to that descriptor. Actual XNU execution, interrupt delivery, storage,
input, and stable graphical startup on the phone remain separate gates.
