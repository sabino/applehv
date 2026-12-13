# 92. Offline iPhone activation research

1 October 2026. This records offline research and an isolated runtime
experiment for the owned PinePhone / emulator M68AP 4A102 profile. It does
not distribute firmware-specific Apple instructions, modified Apple code,
activation records, identities, or credentials. The stock-screen integration
and isolation are in
[Chapter 91](91-pinephone-m68ap-profile.md).

## Authorization and research classification

The repository owner explicitly authorized this local compatibility experiment
for preservation research. The research question is whether the exact 4A102
userspace can reach and retain its normal offline UI state on the owner's QEMU
environment and PinePhone when the original iPhone hardware and historical
service path do not exist. The word `Activated` is the stock guest's state
label. Reports must state that the experiment changes the legacy guest's local
activation decision; they must not imply an Apple account, carrier, or server
accepted the system.

The activation path has no Apple account, borrowed iPhone identity, or reused
activation record. The experiment uses synthetic activation inputs, sends no
activation traffic, leaves the Apple root volume unchanged, and keeps all
private data-volume work under ignored `work/` paths. It does not address
Activation Lock, Find My, carrier locks, FairPlay, or any supported Apple
device. These boundaries make build, QEMU, physical PinePhone,
storage-isolation, rollback, and regression tests appropriate research actions
under the owner-approved exceptions in `AGENTS.md`.

The exact candidate may be rerun in a fresh isolated QEMU evidence directory
without another permission exchange. On 1 October 2026 the owner also
explicitly authorized staging and running that exact candidate on the physical
PinePhone. The separate M68 selector and the repository's reviewed staging,
rollback, and recovery procedure are mandatory. A proposed action outside the
documented boundary should be omitted without preventing the remaining tests.
[Chapter 93](93-m68-activation-test-handoff.md) provides the operator checklist
and a ready-to-paste agent handoff.

“No activation-server or carrier traffic” in this chapter applies to the
activation transaction. It does not prohibit later physical modem development.
After this acceptance gate, the project intends to adapt CommCenter-facing
transport to the PinePhone EG25-G and test communication through a SIM/account
or private cellular test network the owner is authorized to use. That work uses
the modem's own identity and is tracked separately from activation; it does not
reuse an iPhone identity or remove a carrier lock.

## Historical evidence and current uncertainty

Apple's [June 2007 activation announcement](https://www.apple.com/newsroom/2007/06/26Apple-and-AT-T-Announce-iTunes-Activation-and-Sync-for-iPhone/)
describes iTunes-mediated activation and carrier service enrollment.
The owner's [historical presentation reference](https://theapplewiki.com/wiki/IPhone_Hacking_Presentation_-_History_1.0-1.1.4)
separates activation, application-processor jailbreaks, and baseband unlocks.
It is a retrospective transcript from 2009, not evidence that a particular
activation service is unavailable in 2026.

Jon Johansen's [original July 2007 report](https://nanocr.eu/2007/07/03/iphone-without-att/)
reports non-cellular use and a local server approach. It predates 4A102 and
does not establish a suitable method for this profile. Its executable,
patches, and server impersonation are not used here. ZiPhone/baseband unlock
workflows likewise do not supply the PinePhone's missing iPhone hardware.

Apple's [current activation troubleshooting](https://support.apple.com/en-ie/109326)
describes supported-device activation and SIM/service problems. It makes no
specific promise about this obsolete build on non-Apple hardware. The claim
that the 4A102 activation service is permanently shut down remains unverified.
No activation-server or carrier traffic was sent to test it.

## What the local stock binaries establish

The extracted M68AP lockdownd and SpringBoard exactly match the private
4A102 binaries already analyzed in Ghidra. They were hash-compared before
reusing that analysis; similarity of product names alone was not assumed.

SpringBoard connects to lockdownd and reads `ActivationState` as a string.
It distinguishes unactivated, activated, soft-activation, identity-mismatch,
and missing-SIM states. It also tracks whether registration has occurred.
This is distinct from the iPod's simpler local setup state previously
measured in [Chapter 85](85-pinephone-local-setup-and-backlight.md).

The stock lockdownd activation-info path consumes baseband/CommCenter and
SIM information, device certificate material, and certificate/signature
operations. Missing inputs become errors. This establishes why copying the
iPod setup result is not proof of iPhone activation. The separate brick-state
transition and activation-state reporting must also not be conflated.
The baseline data ark was created by stock lockdownd during an isolated
boot; no activation state was changed by the agent.

## Exact local decision path

Ghidra analysis of the exact private binaries narrowed the no-record path to
two lockdownd decisions. One chooses the state string later published through
lockdownd's existing setters and notification path; the other chooses the
brick-state Boolean. The isolated integration changes those two decisions in
memory after the exact process image is mapped. It does not edit the HFS root,
create an activation record, or substitute a ticket or certificate.

SpringBoard already maps stock `Activated` to its normal state. A first QEMU
run nevertheless showed the stock “Waiting for activation” alert. Readback of
the disposable data volume explained this result: lockdownd had persisted
`ActivationState=Activated` and `BrickState=false`, while SpringBoard had
rewritten its cached registration-notice Boolean to false during startup. An
offline plist seed was therefore rejected as the solution. The final candidate
uses one separately guarded in-memory SpringBoard decision so that the cached
startup value cannot reintroduce that alert.

The public transaction code contains no firmware address or Apple instruction.
Private integration supplies a wider exact-build guard around each changed
site. The transaction suspends the retained task, requires all words to be
either original or already replaced, validates the executable mapping even for
`ALREADY`, establishes a private writable mapping, verifies every write,
synchronizes code, restores both protection fields, and reads those fields
back. A rollback whose bytes or protections cannot be verified leaves the task
suspended; private integration treats that as fatal. This addresses two review
points directly: patched bytes alone do not prove a safe `ALREADY` state, and a
successful protection callback alone does not prove restoration.

The linked [Legacy iOS Kit repository](https://github.com/LukeZGD/Legacy-iOS-Kit)
and its [hacktivation documentation](https://github.com/LukeZGD/Legacy-iOS-Kit/wiki/Hacktivation)
support the high-level distinction between a lockdownd runtime/binary route and
a stock-format state route. Its documented hacktivation range begins with iOS
3.0, and its current implementation does not supply an iPhone OS 1.1.4 M68AP
answer. No Legacy iOS Kit binary patch, restore flow, or activation artifact is
used here.

## Isolated QEMU result

The final `qemu4` run installed one guarded SpringBoard word and two guarded
lockdownd words. Both receipts reported `result=1`, `suspended=0`; there was no
rejection, failed transaction, unsafe transaction, or panic. Captures at 20 and
25 seconds after the framebuffer client show the stock lock screen and slide
control without the activation alert. The headless tree does not provide the
touch path needed to unlock it, so the home screen remains a physical
acceptance item.

The guest accepted the clean-reboot command at 90.18 seconds and printed
`MACH Reboot` at 94.0 seconds. The isolated data volume retained attributes
`0x80000100` and passed read-only `fsck_hfs`; the root copy remained byte-for-byte
equal to its source. The four pinned N45 kernel/display/storage/timer hashes
were unchanged before and after the build and run. Compact evidence is in
[the activation validation](../validation/pinephone-m68ap-activation-2026-10-01.json).

## Physical follow-up

The physical candidate now passes the no-alert, home-screen, Settings and
Photos touch checks confirmed by the user. Both install receipts succeeded;
clean reboot, full data fsck exit 0, unchanged root and preserved N45 hashes
passed. The stock bundle and pre-run data rollback are retained. Screenshot
capture remains unresolved: the user saw no flash and recovery found no
saved TIFFs. Camera capture and saved-photo viewing are not accepted.
[Physical results](91-pinephone-m68ap-profile.md#physical-home-screen-acceptance-1-october-2026).

CommCenter starts, but baseband, proximity/ALS, vibrator, and audio routing are
not accepted. Recorded serial, SDIO, and Bluetooth failures are listed in
Chapter 91 without declaring unsupported MMIO successful. This activation
work enables offline UI use; it does not implement carrier service, baseband
unlocking, or network activation.
