# Trial boot recovery and queued profile acceptance

The owner's 2026-10-06 request requires automatic recovery from a freeze before
XNU, without restoring the retired three-minute runtime cutoff. Trials arm
WDOG0 at the first initializer branch and keep it alive from the kernel timer.
Production profiles keep boot/runtime watchdogs off. The final drained-restart
fallback remains independent.

## Original initializer and timer adapters

`scripts/build_pinephone_trial_watchdog.py` only creates new files under `work/`.
It accepts pinned initializer hashes and exact adapted build/ABI checks from
`specs/guest/trial-watchdog-bindings.json`. The A64 trampoline uses a verified
empty initializer slot, preserves the Image header apart from its branch,
changes only x16/x17, and resumes the original entry with x0–x3, SP and LR
untouched. It preserves unrelated fields while selecting whole-system reset,
the 16-second timeout and the WDOG0 reload key.

The original XNU timer adapter maps the existing physical register page through
the build's own IO mapping routines. It publishes that mapping before enabling
the original timer. PPI30 reloads only the inherited long trial timer, preserves
the original signal call's arguments, acknowledges IRQs on the original route,
and skips pets once native shutdown begins. A final one- or two-second reset
mode can never be extended by this adapter. There is no elapsed-runtime limit.
Kernel interrupts continuing to run do not establish userland responsiveness.

The register layout and timeout/key behavior are checked against the pinned
[Linux v6.12 sunxi watchdog driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/watchdog/sunxi_wdt.c).
Physical recovery remains a separate acceptance test.

## Checks and physical sequence

Original CPU fixtures execute the compiled A64 entry and ARM IRQ callback:
entry register preservation, read/modify/write values, timer-call preservation,
short-reset refusal and stopped-shutdown refusal. Host C fixtures cover failed
mapping, alignment, mode admission and publication without MMIO writes. Binding
tests reject an implicit trial and mismatched images, prefixes, slots or branch
instructions.

First run an initializer-only intentional stall, with no XNU/filesystem mount.
Source its guarded profile from AHVBOOT while UART is active and sticky
Jumpdrive recovery is selected. Expect reset and Jumpdrive without owner help.
Then test the queued changes separately, with volatile data writes and fresh
protected readback between windows:

1. M68AP 1.1.4 manual Camera plus cleanup bridge/final halt; then N45AP halt.
   Check ordinary lock/home UI beyond the old replay point, manual Camera,
   battery level/charging and actual Power-slider poweroff.
2. 7E18 battery registration alone. Check the stock battery icon/charging and
   Power-slider shutdown with the accepted memory layout.
3. 7E18 enlarged native-driver reservation and corrected CPU-table binding.
   Check boot, unlock, touch, Camera regression and clean shutdown.

The initializer-only stall is physically verified: uninterrupted UART captures
WDOG0 reset, a second U-Boot and automatic Jumpdrive recovery 22.165 seconds
after sourcing. XNU never starts. The capture closes with remote acknowledgment
and automount resumes.

The first iOS hand gate also passes: the owner accepts the M68 manual Camera,
battery/charging and complete Power-slider poweroff. The long trial timer
remains active beyond three minutes without a runtime cutoff. UART records
kernel-ready mode `0xb1`, stock halt and native drain success and stays open
through the hand test. Its deliberate end is retained as a paused capture
receipt, with owner acceptance and recovery recorded separately. Full
read-only recovery verifies all 14 regions, unchanged protected storage and
clean 7E18 root/data. The N45 hand gate and its separate recovery now pass too:
normal UI, battery/charging and complete Power-slider poweroff. The battery-only
7E18 hand gate also passes independently on the old memory layout: battery
icon/charging and complete Power-slider poweroff, continuous UART and a clean
14-region read-only recovery. The corrected enlarged-RAM trial also passes
owner UI/Camera acceptance and its separate protected recovery. Continuous
UART covers the hand test but has no halt marker; the owner's shutdown report
and subsequent verified Jumpdrive shell are recorded separately. Production
promotion and ordinary restart in that relocated profile remain.

The scoped immutable-COW 4A102 QEMU regression reaches BOOT_TIME and stock MACH
Reboot with manual Camera policy and an unchanged card. Its inherited watchdog
state is an explicit synthetic loader fixture; it does not execute the phone's
initializer. The first regression caught an obsolete secure timer binding.
The adapter now decodes and checks the original nonsecure B.W target instead.
CPU checks pass, as do all 64 CTests and 659 Python tests (two optional skips).

The initial 2026-10-06 recovery checked all 14 regions through
read-only Jumpdrive exports. M68/N45 data matched the latest owner-period
baseline, 7E18 root/data were clean, and filesystem checks passed. Automount
resumed after recovery. Original userland text, protected regions, partition
tables, clocks and voltage policy stay unchanged.

## Legacy production watchdog correction

Inspection of the pinned legacy production timers finds three original
button-start MMIO stores that still arm a long recovery watchdog. Production
must omit that arm as well as the new trial-entry arm. The
[host-only builder](../scripts/build_pinephone_legacy_production_timer.py)
admits the exact complete M68 or N45 kernel/timer and owned block, replaces
only those three original stores, and retains the prepared mapping publication
needed by the independent final-reset and panic adapters. It never stages files
or edits Apple text. The normal loader must also clear an inherited WDOG0
enable bit while preserving other fields before entering the initializer.

Four explicit Unicorn/guard tests pass, covering both builds, unchanged
register/stack/mapping contracts, no arming stores and rejected stale inputs.
The full tree passes 64 CTests and 663 Python tests with three optional CPU
classes skipped under system Python. A scoped M68 COW QEMU boot/reboot
executes the exact production button-start block with watchdog mode zero,
manual Camera and stock MACH Reboot, preserving its immutable card. Its COW
timer still contains the inactive trial IRQ adapter; it does not execute the
phone initializer or establish physical production-off acceptance.
The [compact receipt](../validation/pinephone-legacy-production-watchdog-off-2026-10-06.json)
pins both output hashes and those limits. These production candidates are not
installed; the accepted hand trials remain separate from promotion.

After these gates and the owner's AHVBOOT growth review, measure the
4A102/7E18 graphics mapping and frame costs before porting the cache-policy
hook. USB enumeration follows that measured change.

## Explicit unattended lease (7 October)

`--unattended-seconds N` selects a finite pet lease (1–3600 seconds) for
an isolated trial. The generic 24 MHz counter is checked independently of
kernel-thread progress; an unexpected frequency fails closed. On expiry,
IRQ forwarding continues but watchdog pets stop permanently, allowing WDOG0
and RTC F to recover to Jumpdrive. A short final-reset timer is never extended.
The default remains indefinite pets for supervised hand tests; production
boot/runtime watchdogs remain disabled. The first USB clock trial selects
120 seconds and volatile writes only. This protects against timer-alive
thread stalls as well as the existing early-boot/IRQ stalls. Physical proof
of this new lease is pending.
