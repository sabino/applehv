# AArch32 user SWP compatibility on the physical PinePhone

Active issue: AHV-024. The original 4A102 XNU reached user ARM code on the
PinePhone after MMC2 read completion 472. The bounded UART observer in
`work/native-xnu-user-undef-observer-preserve-r12-20260926-030/` recorded a
VFP instruction at `0x2fe08004`, then repeated undefined exceptions for ARM
`SWP r2, r1, [r0]` (`e1002091`) at `0x2fe25724`. This is a measured CPU
compatibility barrier, rather than a boot-logo or storage-read failure.

The tracked `platform/native/pinephone-xnu-compat/` core recognizes the
architectural SWP/SWPB opcode class in **user ARM state**, decodes word and
byte width and register operands, checks ARM conditions from saved NZCV, and
updates destination and PC only after its exchange callback succeeds. It
uses no dyld PC, process ID, library name or single opcode constant as a
dispatch condition. PC operands, reserved condition `0xf`, unaligned word
addresses and non-user/Thumb exceptions do not perform a swap. The existing
XNU undefined handler remains the fallback. The cross-build command is:

```sh
python3 scripts/build_pinephone_xnu_swp.py work/swp-core-new
python3 -m unittest tests.test_xnu_undef_probe tests.test_xnu_swp_emulate
```

The cross-build produces a firmware-independent relocatable AArch32 object.
Exact 4A102 addresses, the patched call site and private firmware input stay
under ignored `work/`; they are not in the distributed module.
`scripts/build_pinephone_xnu_swp_bundle.py` separately links that core to
caller-supplied local XNU bindings and creates isolated kernel/timer work
copies. It requires source hashes, original call bytes and placement addresses,
rejects a nonempty timer slot or changed input, and does not stage a device.
Its synthetic tests use original fake images and verify the output is confined
to the one call instruction and reserved timer slot. A local rebuild of the
private run-031 inputs produced byte-identical kernel and timer SHA-256 hashes
to the earlier physical candidate. This checks reproducibility of the image
assembly; the new build itself has not run on hardware.

The physical binding currently uses the original XNU `copyin`/`copyout`
routines with interrupts already masked by its undefined vector and only CPU0
active.
This was sufficient for the resident addresses observed so far. It is **not
yet validated as a fully atomic, fault-correct exchange** for other threads,
copy-on-write, read-only or unmapped pages. A failed callback leaves the
saved state unchanged and delegates to XNU, whose resulting signal semantics
are not yet established. These limitations prevent claiming universal
runtime SWP support even though the decoder is general.

Physical run 031 used that binding with the original verbose storage module.
UART logged a successful swap at `0x2fe25724`, then the storage completion
sequence advanced from 472 to 6,299 before a spontaneous reset to U-Boot.
No XNU panic, HFS mount or launchd line appeared. A follow-up one-shot run
032 changed only the storage module's existing transfer-trace flag, leaving
the kernel hook and timer module unchanged. It retained error logs and
removed routine per-sector messages. UART logged the original dyld swap and
eleven further successful swap receipts at `0x30095ff4`, including user
addresses `0x3800254c` and `0x1b038`, before another spontaneous reset.
The private UART captures and hashes are indexed in
[the validation record](../validation/pinephone-user-swp-2026-09-26.json).
The quiet run has no per-sector counter, so its amount of storage progress
cannot be inferred from the smaller UART file.

After run 032 had returned to Jumpdrive, its read-only power-supply sysfs
reported **1% battery, 3.424 V, Charging and about 269 mA**, with USB online.
The A64 watchdog mode register read zero in Jumpdrive. That reading does not
establish the watchdog state during XNU. Low battery is a plausible cause of
the resets, but the PMIC reset reason and XNU-time voltage were not captured.
The next long physical run should use a sufficiently charged battery and
record power/reset evidence before changing more kernel code.

The [Linux ARM64 obsolete-instruction implementation](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/kernel/armv8_deprecated.c)
is the primary reference for the opcode mask, condition handling, exclusive
exchange, fault handling and PC advance. The [Linux ARM implementation](https://github.com/torvalds/linux/blob/v6.18/arch/arm/kernel/swp_emulate.c)
also shows a fault-recoverable `LDREX`/`STREX` loop. Neither source proves
that XNU's user mappings or fault recovery have identical semantics.

Next acceptance: bind an exchange primitive that preserves user permissions,
copy-on-write and atomicity, test SWP/SWPB through multiple physical caller
addresses, then establish why the phone resets after progressing beyond the
first swap. A physical `/dev/disk0s1 on /` mount and launchd line remain the
next boot milestones.

## Later charged control

Physical run 035 at 88% battery captured the read-only root mount and
launchd/launchctl, followed by writable-mount permission failures and an HFS
writeback panic. Those boot milestones are now established; the earlier
reset cause and the SWP backend fault/COW/atomicity limits remain open. See
[the current storage and clock frontier](80-pinephone-clock-and-storage-reliability.md).
