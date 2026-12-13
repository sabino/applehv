# Bounded XNU entry from the physical display handoff

AHV-024 remains in progress. The new nonsecure clock adapter and physical-intended
A32 kernel handoff reach the original early XNU console in security-enabled QEMU.
The first RAM-only attempts stopped after the handoff marker. A later traced
run022 confirms original kernel entry assembly executes through table building
and its early cache loop, before TLB invalidation. Physical XNU console and a
completed MMU transition remain unverified; this is not a full OS boot result.

## Implemented

- `platform/native/pinephone-xnu-a53-timer/timer-ns.c` and `timebase-ns.S`
  adapt the observed single-CPU clock ABI to Group 1/PPI30. The existing FIQ
  implementation remains available for the older software reference.
- `platform/baremetal/pinephone-secure-kernel-entry` supplies an original EL3
  reset wrapper for QEMU. It configures the same secure timer group prerequisite,
  retires inherited timers and enters nonsecure A32 SVC. It is not phone firmware.
- `platform/baremetal/pinephone-a32-kernel-handoff` validates the shared display
  descriptor and private boot arguments, draws an entry message, records stage100,
  then branches to the supplied kernel entry. It reuses the display handoff's
  local vectors and stack. Its builder accepts addresses, not firmware resources.
- `platform/native/pinephone-xnu-console/journal.c` appends committed AHV1
  events to a caller-supplied mapped page. It rejects invalid/unaligned headers
  and freezes at 508 records. The private console binding obtains the mapping;
  the public helper contains no kernel addresses.
- `scripts/run_pinephone_fel_kernel_upload.py` validates an explicit manifest,
  freezes and hashes every blob, trains DRAM once, and verifies each 128 KiB
  RAM write including zero padding through declared reservations. Execution
  remains a separate guarded operation. Default invocation is plan-only.

No Apple code or firmware-derived substitutions are included in the tracked
implementation. The private stages and captures remain
under ignored `work/` paths.

## Clock ABI and its limits

The observed IRQ entry constructs the saved state and invokes the callback
installed in per-CPU data. The new callback acknowledges ID30, retires CNTP,
completes GIC EOI with the full acknowledgement word, marks the existing clock
signal pending and calls the original CPU signal dispatcher. It then returns
through the ordinary IRQ frame. It does not construct a synthetic FIQ frame.
The pending-clock bit is bit0; the neighboring bit selects a different handler.

Secure firmware assigns the timer interrupt groups. The nonsecure adapter does
not write protected group registers. This follows the already measured route
and primary-source references in [chapter71](71-pinephone-nonsecure-timer.md).
Private bounded QEMU runs observe real clock dispatch and return, with zero
FIQ exceptions. The original timebase installer still initializes legacy FIQ
banked state; an unexpected FIQ parks visibly rather than being acknowledged.

The later IOKit IRQ-registration adaptation still selects the older callback.
It must be converted before extending execution beyond the current guard.
Counter frequency, later cache maintenance, storage and driver startup require
physical validation. The current console stop precedes those drivers.

## QEMU evidence

`work/native-xnu-ns-journal-handoff-run-001` loads the exact original A32 payload
embedded in the physical initializer, with separate hash-reviewed private kernel,
bootargs, tree and adapters. It runs with `secure=on`, without a virtual SD.

- Stages100,101,102; 268 console callback bytes, corresponding to the captured
  Darwin/XNU through iBoot-version UART text (UART inserts CR for each LF).
- Four ID30 IRQs and four clock-handler returns, failure zero and ready one.
- Zero FIQ exceptions, no pflash writes, unchanged input hashes, QEMU exit zero.
- 20,319 nonzero scanout bytes; scanout hash matches the earlier bounded console.

Run002 adds first-character markers105/106 after serial/video return. It passes
with three IRQs/returns, identical pixels and all expected markers. These are
bounded kernel-console results, not graphical userspace or full device emulation.

## Physical experiment and recovery

The manifest in `work/pinephone-kernel-preload-001` explicitly reserves seven
blobs: initializer, kernel, tree, arguments, original storage adapter, console
guard and NS timer. Upload001 verifies 103 chunks and reports 3072 MiB trained
DRAM. Storage is not accessed. The unchanged initializer hash is
`269c798dd91769378ba0df169d04de390a711c4c5060fd93ecf300818e17317a`.

Physical run019 records 153 consecutive committed events through stage100,
including the intended branch and argument addresses. No stage101 or console
byte is present. Watchdog recovery occurs after 16.907 seconds, FEL reappears
at 003:033 on the same USB port and the saved SRAM page is restored and verified.
The guard runner's `passed` flag covers recovery and journal retrieval; it does
not establish successful kernel execution.

The Vimzo source showed the sideways phone before the run but supplied its
standby placeholder during the run. Therefore this attempt supplies no camera
confirmation of the displayed kernel-handoff message.

Run020 uses the same initializer and adds markers before first serial output,
after serial and after video. It again retains 153 clean records through stage100
and zero console bytes; recovery takes 16.912s and SRAM restoration passes.
The Vimzo feed is available this time: frame010 shows the RGB pattern, frame030
the initializer text, and frame060 the A32 kernel-entry message. That message
appears late in the watchdog window. A blocked serial call alone cannot explain
the absent pre-serial marker; earlier kernel startup or the journal mapping
remain possible, as does insufficient time after display initialization.

The independent `scripts/check_pinephone_xnu_console.py` rejects these physical
journals and accepts the combined QEMU journal. It requires the ordered handoff,
console and matched guard records, console bytes and five matching timer/status
values, without inferring physical execution or watchdog recovery.

## Time-budget control

NuttX patch0019 makes the diagnostic frame count configurable, defaulting to
its established eight frames. The separately checked initializer built with
`EXTRAFLAGS=-DAHV_BOOT_TEXT_FRAMES=1` removes seven 900ms holds and their drawing
work. Its image hash is
`3edcbafbe8260ef6da429b7f1418d2378161e6e3b86842a643d719df2d4e0b70`.
All six kernel/tree/argument/adapter blobs are byte-identical to run020.

Run021 still ends at stage100, with 146 clean records and no console byte.
The entry message is already visible by camera frame040 (roughly 10s into the
recording), providing several more seconds before the unchanged watchdog.
Recovery takes 17.028s, SRAM restoration passes and the phone is left in FEL
at 003:035. Removing the diagnostic delay did not cross the observed frontier;
an earlier kernel checkpoint is needed to locate it.

Source verification passes 14 CTests and 285 Python tests plus repository audit.
Patch0019 reapplies exactly; compile checks accept default/1/8 and reject -1/0/9.
The board object disassembly verifies one frame for this private fast build.
These counts include the journal, multiblob upload and console-evidence tests.

## Physical kernel-entry checkpoints

A fresh private stage adds original journal trampolines at two reviewed ARM
instruction sites: kernel entry and immediately before TLB invalidation. Each
saves/restores r0–r12, LR and condition flags on the still-valid, aligned handoff
stack, records one event and replays the displaced instruction before continuing.
The 376-byte helper occupies previously zero padding in the reserved NS timer
module. It accesses SRAM only while the MMU is still off. Derived instruction
substitutions, literal bindings and the private images remain untracked.

`work/native-xnu-earlytrace-run-001` passes in QEMU with stages100,110,111,101,
105,106,102, four returning clock IRQs and identical boot-text pixels. The same
kernel/module hashes are verified in physical upload004, with the one-frame
initializer unchanged.

Physical run022 records 148 clean events, including stages110 and111. This
establishes execution of the adapted kernel's initial assembly: it has built the
initial tables and passed its data-cache maintenance loop. Stage111 is **before**
TLB invalidation, instruction-cache invalidation, domain setup and MMU enable;
it does not prove those operations or the later virtual C entry completed.
No first-console marker or console byte is recorded. Recovery takes 17.033s,
the saved SRAM is restored, and the phone is left in FEL at 003:036.

The next discriminating checkpoint is after MMU enable or at virtual `arm_init`
entry. Low physical SRAM cannot be used there without an explicit valid mapping;
an exception recorder must also respect the new address space. Preserve the
existing bounded recovery and record faults rather than guessing from the screen.

The decoder labels stages110/111, and the console checker accepts this ordered
pair before its existing console/guard evidence. Synthetic tests reject missing
or reversed entry markers. The final suite passes 14 CTests and 286 Python tests.

## Next acceptance

Obtain a physical first-console marker, complete bounded console byte stream,
matched guard and returning timer IRQs, plus readable panel output and checked
FEL/SRAM recovery. Markers before/after first serial and video output distinguish
those calls from earlier entry failures. If no first-console marker appears,
instrument kernel entry/MMU startup rather than assume a serial or display fault.

The NuttX upstream UART comment assumes full U-Boot initialization, but our
already applied patch0001 explicitly configures UART0 for direct FEL entry.
Missing UART initialization is therefore not established by that comment.
This checkpoint does not provide a flashable OS image, SpringBoard, touch,
physical filesystem access, audio, Wi-Fi or modem support.
