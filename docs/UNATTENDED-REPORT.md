# Unattended progress

Updated 7 October 2026. Started from `ffe171b`; scope and limits are in
[AGENTS.md](../AGENTS.md). Historical checkpoints remain in git and the
private report copy recorded in the display validation.

## Current result

**Paused at the owner's request after finishing the current trial and recovery.**
The physical `iphone313-emmc-usb-reconnect2` trial passes usbmux discovery,
stock pairing/ValidatePair, paired ideviceinfo, streaming syslog, AFC and a
read-only ifuse media mount **without restarting host usbmuxd**. One phone-side
soft disconnect/reconnect made preflight retry successfully. The extra 75s
listener delay alone still did not list the device. Measured timing is 75.011s
from listener to first attach, 75.028s to retry and 250.702ms electrically OFF;
one retry was attempted, with a configured cap of one (policy maximum two).

USB serial and stock UniqueDeviceID remain the same synthetic 40-hex value.
Paired serial/MAC/ProductType properties match; unauthenticated requests for
those four fields returned empty values, which are retained as a limitation.
The prior three accepted boots establish stable identity; this new no-restart
path has **one** physical boot. A second cold-boot repeat, cable lifetime and
daily USB promotion remain open. idevicebackup2 was tried again and reports the
absent com.apple.mobilebackup2 service; no complete backup is claimed.
Read-only ifuse retrieves the same accepted 183524-byte Camera Roll JPEG,
then cleanly unmounts and reaps its child.

The trial returns automatically to eMMC Jumpdrive at 508.828s. Recovery passes
all 12 protected intervals, 869 staged boot files, FAT and 7E18 root/data HFS
checks and clean bits. M68/N45, the whole 7E18 window, GPT and bootloader hashes
remain identical. UART and capture children are released; udiskie/gvfs are
resumed. The final laptop check sees Jumpdrive and 136 GiB free (85% used).
All 66 CTests and 808 Python tests pass, as does the strict read-only 1.1.4
QEMU boot/reboot regression. No Apple userland text, physical guest data,
CPU clock, partition table, bootloader or SD change was made.

The strict original capture runner remains failed: ten unknown-ownership
events and six missing bulk completion identities prevent a whole-capture pass,
with zero reported dropped events. Service acceptance does not erase that
receipt. Background syscall evidence returns all 4660 encrypted bytes through
stock receive with errno zero; copied user bytes, TLS decryption and dispatch
remain unproven. The observer retains 96 of 1026 calls (930 omitted explicitly),
and nine of 44 USB-worker samples contain valid copied user state.

**Next on resume:** repeat this no-host-restart path once, then USB networking
(AHV-037) and audio (AHV-041). Receive-path diagnosis stays in the background.
Neither networking nor audio was started after the pause request. No new hand
test is needed; existing daily 1.1.4/time/restart/sensor checks remain in
[OWNER-TODO](OWNER-TODO.md). [Trial and recovery validation](../validation/pinephone-usb-phone-reconnect-2026-10-07.json),
[design and limits](drafts/7e18-usb-phone-reconnect.md).

## Earlier checkpoints

Saved host evidence narrows initial preflight to the first encrypted ValidatePair:
clear Pair, StartSession and TLS handshake complete, and the 4696-byte OUT URB
completes successfully, but no reply follows before timeout. Stock 7E18 receive
and request dispatch are being inspected through Ghidra before another trial.
The existing two-boots/services acceptance still includes the restart fallback;
it does not pass the new automatic-preflight gate.

The third unchanged-profile boot repeats that failure after a 45-second normal
discovery wait. Recorded restart fallback then passes pairing/info/syslog/AFC.
**Read-only ifuse now passes:** DCIM lists, the accepted 183524-byte JPEG has
the same SHA-256, the mount is ro/nodev/nosuid/noexec and is cleanly unmounted;
its foreground child exits. **idevicebackup2 was tried:** stock lockdownd rejects
com.apple.mobilebackup2 as Invalid configuration; this build supplies the older
mobilebackup service. No backup is claimed. Full host payload capture has no
truncated bytes or dropped events; cutoff ownership limits remain explicit.
Recovery passes all protected intervals and boot files/HFS/FAT, UART released,
automount restored, phone in read-only eMMC Jumpdrive. Next: locate the first
encrypted request through the native receive/descriptor path, then networking.
The receive-boundary diagnostic now runs on the phone: all 47 non-empty
transfers match host source checksums, and descriptor write counts and
synchronize/complete results pass. The encrypted 4696-byte request reaches that
boundary intact; destination contents and stock BSD/TLS consumption remain
unproven. No host restart is used and automatic preflight still times out.
Automatic recovery passes; a stale prior-router reference in the first recovery
was corrected in a separate retained rerun. All 12 protected intervals, 831 boot
files, FAT/HFS and photos pass; automount is restored. Tests pass (66 C/803
Python) and the strict 1.1.4 regression passes. The descriptor-readback sibling also passes physically: all 49 non-empty
receives compare byte-for-byte, with no short reads or mismatches. Its first
encrypted request arrives as 110+73+4585 bytes; normal discovery still times out.
Automatic recovery and all 12 protected intervals/850 boot files/FAT/HFS/photos
pass; automount is restored. Both required test suites/regressions pass. Next:
stock mux/socket receive and the actual USB worker, with exact-build kernel
scoping and no Apple userland changes.
[Descriptor readback](../validation/pinephone-usb-receive-readback-2026-10-07.json).
[Receive evidence](../validation/pinephone-usb-receive-boundary-2026-10-07.json).
[Third-boot ifuse and backup evidence](../validation/pinephone-usb-ifuse-2026-10-07.json).

**Local USB services pass on the physical PinePhone.** The listener-gated
trial holds MUSB off until stock lockdownd listens, then Linux enumerates
PINE64 / PinePhone v1.2a at 124.101s. One authorized host usbmuxd restart was
used after the positive listener marker. Stock local Pair/Validate, paired
ideviceinfo, syslog relay and AFC all pass. AFC retrieves an existing Camera
Roll JPEG whose hash matches the accepted owner readback. USB serial equals
stock lockdownd's actual synthetic UDID; paired serial/MAC properties match.

The identical second boot also passes Pair/Validate, info, syslog and the same
AFC photo hash, with the same actual stock UDID and paired serial/MAC values.
It needed one host restart after a 35s normal-discovery wait: the first stock
ValidatePair returned receive timeout −7 despite listener-before-attach. The
transport cause of that timeout remains open. The second trial automatically
returns to Jumpdrive at 388.788s; its full recovery also passes 12 protected
intervals and 812 boot files, 7E18 HFS/FAT and unchanged FAT bytes. Automount is
restored and the phone is left in read-only eMMC Jumpdrive.
Daily USB promotion remains open. Cleanup returns BUSY −2 and retains
dependencies until reset; clean unload and ten replug cycles remain open.
The original runner stays failed because
whole usbmon payload completeness is false; capped transfers and cutoff
ownership are explicit limits, with zero dropped events.

Next USB work is the initial ValidatePair request/response timeout, then clean
native USB shutdown and reconnect lifetime before daily promotion. No missing
baseband/SIM shim, TLS change or Apple userland text patch was added. Remaining
owner hand checks are the existing daily 1.1.4, visible time, ordinary restart,
graphics and sensor checks in OWNER-TODO; USB repeats need no hand test.

The first automatic eMMC Jumpdrive recovery completes at 388.802s. Its fresh
checks pass all 12 protected intervals and 812 boot files, 7E18 HFS and FAT,
with UART released and automount restored. All 65 CTests and 801 Python tests
pass, plus two focused integration tests; the fresh strict 1.1.4 QEMU regression and router
dry-run/publish/restore pass.
[Physical USB services](../validation/pinephone-usb-local-services-2026-10-07.json).
[Build/staging checks](../validation/pinephone-usb-listener-gate-2026-10-07.json).


**Combined physical diagnostic and automatic recovery pass.** Lockdownd stays
alive and listens on TCP62078 by sample18; CommCenter completes genuine launchd
check-in and its available main-thread samples are in the normal CFRunLoop.
Lockdownd's own current-boot log records activation-key creation before the
listener. Its main thread samples show ICU locale work, CESM initialization
IPC, then the notification runloop. No absent-baseband shim is warranted.

Linux enumerates at83.705s, but usbmuxd's initial preflight precedes the listener
and fails. Pairing/info/syslog/AFC remain pending. The next candidate holds
MUSB soft-connect until a valid listener observation, with a180s fallback and
one clean reconnect if attachment happened early. The owner also authorizes
passwordless `systemctl restart usbmuxd.service` after listener readiness as
a host fallback. PINE64/PinePhone v1.2a strings are included in that candidate.

The bounded log, all25 samples and bootstrap section complete; the independent
dump watchdog returns to Jumpdrive automatically at248.893s. Recovery verifies
all12 protected intervals and793 boot files, 7E18 HFS/FAT checks and preserved
photos. UART is released and automount resumed. The original runner remains
failed because whole-usbmon ownership completeness and early trace-marker
checks were not met; diagnostic acceptance does not erase those limits.

All65 CTests/799 Python tests and the fresh strict1.1.4 QEMU regression passed
for the diagnostic build. The activation-only identity guard works physically;
USB serial is the predicted synthetic UDID, while actual stock GetValue and
two-boot stability still need verification.
[Physical result](../validation/pinephone-lockdownd-combined-physical-2026-10-07.json),
[static findings](drafts/7e18-lockdownd-startup-static.md).

**Historical first-SYN trial:** **The SYN snapshot finds lockdownd alive with no observed TCP62078 listener;
lo0 is UP at127.0.0.1.** PID18/version18 is present and not exiting. Its
FD0..255 scan finds only two AF_UNIX sockets, neither listening. The captured
boot-to-SYN history has one successful incarnation, zero observed restarts,
and no recorded exit before SYN. The earlier scoped identity query belongs
to that same observed incarnation. Higher PIDs/FDs and older unobserved
trials remain outside the evidence.

The kernel snapshot is complete, but this hardware trial fails automatic
recovery: its230.059s deadline ends during the EP0 dump and no Jumpdrive return
is observed. Six host handshake/SYN/refusal frames still end in stock error61
and RST; no device Mux packet section arrives, so this run has no host/device
frame match. The original failed runner report is preserved. Root releases
the UART owner and stops further trials. The owner returns the phone to
Jumpdrive; mandatory recovery passes12 protected intervals/774 staged files,
7E18 root/data fsck0 and FAT fsck0. Automount is resumed; protected regions
and preserved photos remain byte-identical.
[Snapshot evidence](../validation/pinephone-usb-kernel-snapshot-2026-10-07.json).

The previous physical run changed no Apple userland text, identity, socket
state, CPU clock or production profile. Its checks passed65 CTests/770 Python
tests, with40 additional offline snapshot-parser fixtures. The next prepared
candidate above adds read-only observations and stable identity inputs;
hardware recovery still needs its one captured acceptance trial.

**Previous delayed trial:** enumeration and stock mux v2.0 pass;
port62078 still refuses the local TCP connection.
The isolated delayed trial executes its30-second wait (30.015488s), starts
once, then enumerates05ac:1290 at81.772s. Six complete host/device Mux frames
match byte-for-byte, ending in stock BSD error61 (ECONNREFUSED) and a real
RST. The extra startup delay does not resolve the refusal. No identity, TLS,
pairing or Apple userland text change was made. The next owner-requested
trial above snapshots lockdownd lifecycle/listeners and lo0 at the stock Mux's
real SYN/connect boundary, including prospective exit evidence for PID18.

The delayed trial returns automatically to eMMC Jumpdrive at214.101s,
releases capture owners and resumes automount. Recovery passes12 protected
intervals/755 staged files,7E18 HFS clean/fsck and FAT fsck0. Timer error is0;
cleanup−2 retains dependencies until reset and is not a clean teardown claim.
Whole usbmon completeness remains false despite six accepted matched frames:
unknown recovery traffic and three missing cutoff identities are retained as
limits. The original failed runner report is unchanged.
[Delayed-trial evidence](../validation/pinephone-usb-start-delay-2026-10-07.json).

The packet2 timer completes14,843 polls/error0. It returns to Jumpdrive
automatically, releases UART and resumes automount. Recovery passes12 protected
intervals/737 boot files and both7E18 HFS/FAT checks. Six matched frames are
accepted as fault evidence; whole usbmon completeness is false because of
unknown/recovery events, three missing cutoff identities and one queued record
at close, with zero drops. The original runner report is preserved as failed;
a UART leading-CR parser correction validates its unchanged eight packet rows
and passes43 fixtures. No identity or host daemon setting was changed.
[Latest fault](../validation/pinephone-usb-lockdownd-capture-2026-10-07.json).

The preceding two fixes are verified: consumed bulk OUT acknowledgement no
longer echoes read-only FIFOFull, and isolated TX underrun is serviced without
inventing an ACK. INCOMPLETE and the strict backend remain guarded. Each step
passes 65 CTests/763 Python tests plus focused actual-backend ASAN/UBSAN and
old-source fault reproduction. [Latest physical result](../validation/pinephone-usb-underrun-2026-10-07.json),
[exact earlier fault](../validation/pinephone-usb-bulk-observations-2026-10-07.json).

Normal lockdownd/pair/info/syslog/AFC remain unaccepted. Ordinary-user usbmon
access is persistent after the approved Omarchy repair; capture needs no
elevation prompt. Original readbacks, inputs and diagnostic reports remain
intact.

The owner requested calendar repair before the next USB boot. Jumpdrive and
its RTC showed January1970. Normal Linux `date -u -s` and `hwclock -w -u`
set the RTC to synchronized laptop UTC on7October2026. LOSC and both RTC GP
recovery registers match before/after. The guarded 7E18 boot reads current UTC
and initializes its calendar; Jumpdrive still reads current UTC after recovery.
No storage or PMIC write was used for the calendar correction. The owner
selected America/Sao_Paulo. Its private-data timezone update is installed with
rollback: a stock-compatible TZif table avoids the old firmware's obsolete
Brazil daylight-saving rule, and a private symlink resolves through both libc
and CoreFoundation. Full recovery checks all 12 regions and 611 boot files;
photos and protected regions are preserved, and automount is resumed.
The visible clock still needs owner acceptance. The next USB trace uses this
corrected state with RAM-only guest writes and automatic Jumpdrive recovery.
[Calendar evidence](../validation/pinephone-rtc-correction-2026-10-07.json).

**3.1.3 daily hand acceptance passed:** battery/charging, unlock/touch, Power
sleep/wake, upright live Camera, shutter/thumbnail/Photos, complete poweroff
and the same photo after cold power-on. Continuous UART stayed on through
both boots and the owner return to R. Fresh recovery verifies all 12 intervals,
593 boot files and both HFS clean/fsck checks. Only the private data volume
changed; M68/N45, root/GPT/padding and both retained hardware bootloaders match.
All eight baseline original photos/screenshots remain byte-identical; two new
1600x1200 JPEGs and one screenshot decode. Ordinary native restart remains
unaccepted. [Acceptance record](../validation/pinephone-owner313-daily-2026-10-07.json).

- **USB, AHV-036:** configuration and stock mux handshake pass. The kernel
  census finds no observed lockdownd TCP62078 listener while lo0 is healthy.
  The listener initialization stopping point is the next missing fact;
  another unattended boot first requires repaired recovery.
  Earlier EP0/FIFOFull/underrun faults are repaired and separately verified.
  Stable pairing/info/syslog/AFC/networking remain pending.
- **Daily menu:** all three COW siblings pass launchd/display/battery/touch
  UART gates and automatic recovery. Their watchdog-off daily profiles are
  installed. No production entry was booted unattended. Hand checks are in
  [OWNER-TODO](OWNER-TODO.md).
- **10B500, QEMU only:** original two-input virtual P/H Buttons now passes
  actual press/release through preserved stock HID update and keyboard dispatch.
  Diskless boot advances beyond `function-button_hold`, observes CPUIdle
  allocation/setup, then reaches the genuine `function-clock_gate` panic.
  The next truthful clock-gate provider is classified and parked while USB
  proceeds. Full five-input GPIO, physical IRQ, HID client/open, normal banner,
  root/launchd and clean stock reset remain unaccepted. Root verification passes
  65 CTests, 763 Python tests and five focused ASAN/UBSAN tests.
  [Buttons evidence](../validation/ios6-10b500-buttons-2026-10-07.json).
- **Graphics:** timing-only eMMC trial passes 128 presentations. Later 64
  idle frames average 4.792 ms source reads, 7.814 ms CPU expansion and
  12.694 ms total. Sampled pixels do not change in that interval. This is
  neither an animation benchmark nor pure compositor CPU. Cache policy is
  unchanged; fresh complete producer/reader alias proof remains required.
- **Sensors:** one historical real MPU identity/gravity sample is verified.
  The new guarded physical trial passes all five live slot pages, then
  100 consecutive samples with no read errors and complete MPU/TWI restoration.
  The observed callback rate is 6.8 Hz under this diagnostic load, not the
  MPU output rate. A separate finite sibling now passes parent shutdown
  CLEANUP/CLEAN_STATUS through the pinned success continuation, stock
  sync/unmount and post-drain reset. Signed-axis calibration and stock
  PM/client lifetime, HID publication and rotation remain unaccepted.

## Latest hardware and safety

The latest guarded USB trial returns to eMMC Jumpdrive without buttons.
Fresh recovery checks all12 available intervals and665 staged boot files;
FAT, HFS and reserved-region checks pass. Protected windows, photos, loaders
and rollback material remain preserved. Automount is running. No SD was present;
its override remains unchanged.

Production boot/runtime watchdogs remain off. Every unattended trial uses
RAM-only guest writes, the 16-second early watchdog, finite 120-second pet
lease and RTC T/F recovery. CPU clock is unchanged. No GPT, bootloader,
SD, unapproved PMIC or 7E18 Apple userland text changes were made.

The combined source suite passes **65 CTests and 758 Python tests**, zero
skips; audit passes. Disabled display objects remain byte-identical for
4A102 and 7E18. The accepted 7E18 display/input binaries rebuild identically.
The archived 1.1.4 QEMU regression passed. The fresh accepted-payload run
reaches root/display/manual Camera publication and MACH Reboot, but misses
BOOT_TIME: its strict regression fails. All input assets and the backing window
are unchanged. Three missing-marker boots are parked; static inspection narrows the gate to successful startup-child reaping, then
ASL emission. The missing runtime child status remains the next fact; the
acceptance gate is unchanged.

## Decisions and parked work

- Keep the previous 40 ms USB series parked after three attempts. The offline
  status counterexample and address-settle mismatch justify one different,
  measured normal-workloop cadence trial. It shows most later callbacks below
  2 ms but real gaps up to 110 ms; the address/packet gate is not closed.
- Do not port the 4A102 flag-mask cache hook to 7E18's enumerated selector or
  change only a reader alias. A bounded kernel-source probe can identify
  VA/PA/attributes, but complete synchronized aliases need further evidence.
- Preserve stock CPU WFI on 10B500. No Samsung MMIO success stubs, fake rates,
  broad device-tree pruning or permission changes were substituted.
- Sensor callbacks close before cleanup and retain dependencies until reset;
  count zero is not a callback join. The wrapper, profile and actual mapping
  admission now pass. The separate parent shutdown route passes from frozen
  code plus its observed success continuation; there is no direct clean-status
  log. This does not prove stock HID/client lifetime or callback join/unload.
  The finite shutdown ended before touch-client open. Its reset evidence is
  the qualified EL2 request followed by SPL/Jumpdrive; MACH Reboot is absent.
- Owner tests remain daily Camera/Photos, clean shutdown and ordinary restart,
  plus a matched moving UI comparison; ask for continuous UART first. No new
  authority is requested during this unattended period.

## Evidence and local commits

- [USB physical frontier](../validation/pinephone-usb-enumeration-2026-10-07.json),
  [EP0 repair/timer](../validation/pinephone-usb-ep0-2026-10-07.json).
- [Daily profiles](../validation/pinephone-daily-profiles-2026-10-07.json).
- [10B500 QEMU](../validation/ios6-10b500-qemu-2026-10-07.json),
  [CPU-idle/query ABI](drafts/10b500-cpu-idle-clock-abi.md),
  [stock startup version call](drafts/10b500-kernel-banner-frontier.md).
- [Physical graphics baseline](../validation/pinephone-display-timing-2026-10-07.json),
  [live-mapping gate](drafts/7e18-graphics-live-mapping-plan.md).
- [Sensor admission](drafts/7e18-sensor-unattended-admission.md),
  [retained trial parent](../validation/pinephone-input-trial-admission-2026-10-07.json),
  [physical 100-sample stream and recovery](../validation/pinephone-sensor-physical-stream-2026-10-07.json),
  [parent shutdown and protected recovery](../validation/pinephone-sensor-shutdown-2026-10-07.json).

Latest passing commits: `9c58006` bounded sensor mapping guard, `5058430`
physical USB trace/recovery, and `7b1f989` sustained physical sensor sampling.
`7fbf865` records the read-only USB handshake and 10B500 banner frontiers.
This checkpoint adds the passing finite sensor parent shutdown/recovery.
`fdb4d84` records the failed strict legacy QEMU frontier. Earlier checkpoints
remain in git.

Latest USB capture: verified address62, successful addressed descriptor, then
the post-STALL configuration guard fault. Outer UNSUPPORTED `-3` stops the
timer; I/O cleanup `-5` is retained until watchdog reset. No pairing or USB
networking was started. Historical captures above remain preserved.
