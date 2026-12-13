# 112. 7E18 USB device mode

Updated 5 October 2026. AHV-036 is the main track after accepted Camera,
persistence and [native halt/recovery](111-iphone313-native-halt.md).
The target is A64 MUSB peripheral PIO behind the exact 7E18
IOUSBDeviceController ABI, stock IOUSBDeviceFamily and AppleUSBDeviceMux.
Ordinary lockdownd pairing must provide laptop syslog and AFC. USB networking
follows that gate. Sensor work continues separately; camera speed is paused.

## Passing original foundation

The numeric/hash table in `specs/guest/usb-bindings.json` selects only the
immutable 7E18 kernel. It checks 21 code/data prefixes, the complete `0x39c`
base vtable and relevant inherited methods. Unknown hashes, legacy builds,
changed layouts and attempts to enable unvalidated publication reject.
The kernel's metaclass object is initially zero-filled; its normal constructor
changes it. Runtime checks therefore CRC immutable code/vtables and require
the exact live metaclass vptr after ordinary kext loading, rather than comparing
the mutable object with its original bytes.

Original transfer fixtures cover finite bulk/interrupt FIFOs, descriptor
prepare/complete ownership, real IN acknowledgement, actual OUT copy counts,
short packets and explicit ZLPs. Copy/overflow/timeout errors retain progress.
Abort detaches the cancelled chain before callbacks, preserving callback
resubmission as a new queue. Stop rejects new work and completes owned work
once. Isochronous endpoints remain unsupported. These fixtures do not prove
MUSB bus transfers or the stock native request adapter.

The unpublished lifecycle owns the controller, work loop and command gate.
Allocation/start failures unwind them; failed event-source removal retains
resources for an explicit retry. The native probe uses the base's exact
`0x110` allocation, metaclass, protected constructor and deleting destructor,
with an original per-instance vtable and disconnected/unsupported hardware
hooks. It does not instantiate the Synopsys leaf, register a new concrete
metaclass, publish a function, or access MUSB. On the phone, two construct/dispose cycles returned class counts to zero,
with two real constructors, two deleting destructors and no owned resources.

The combined tree passes **61 CTests and 604 Python tests, no skips**, including
both freestanding ARM cross-builds and original failure fixtures. These checks cover the original foundation; the unpublished lifecycle also
passed on the physical phone. Enumeration and pairing are not established.
[Compact evidence](../validation/pinephone-iphone313-usb-2026-10-05.json).

## Temporary native trial

The first trial linked USB at `0xc07f0000` (8,228 bytes) and the standalone
raw sensor diagnostic at `0xc07e8000` (10,324 bytes). The next instrumented
trial uses 9,028 and 10,964 bytes in the same reserved slots. These are below the accepted
boot reservation `0x50840000`, clear of the flat kernel, device tree, bootargs
and existing modules. The exact entry reads that reservation from bootargs
offset `0x10` for initial table construction. The private build checks the
accepted bootargs and includes BSS as explicit bytes; both complete payloads
are CRC-checked before the first call. Staging must verify their exact hashes
and every referenced accepted payload.

It requests two unpublished USB construct/dispose cycles, then MPU temporary
wake, identity/configuration read and three raw gravity samples. Both cleanup
results remain visible. The first trial requested stock BSD reboot after released ownership and
stalled early. The next diagnostic returns to normal boot only after cleanup;
cleanup failure remains visible and blocks continuation. This completion action has no
timed watchdog and does not change the accepted normal profile. The trial uses
a separate AHVBOOT profile with an exact source/RAM guard. UART is exclusive
and active across the run; post-run integrity and automount restoration are
required. The small six-file trial was sourced on the phone after exact byte and RAM
SHA256 checks. AHVBOOT free space was insufficient for a duplicate kernel, so
the script guards and changes 16 existing kernel words in RAM (28 changed
bytes), reuses the accepted kernel and leaves the normal profile/rollbacks
unchanged. Apple userland text is untouched.

USB passed both cycles. The MPU open returned `-4`, with zero samples and
successful cleanup; new instrumentation will distinguish counter frequency,
immutable guards and TWI ownership. The early completion reboot stopped before
`MACH Reboot`; an owner reset returned directly to Jumpdrive under the existing
SRAM recovery record. Do not classify this run as clean-reboot acceptance.
Full read-only recovery found the complete 1 GiB image unchanged, root/data
fsck zero and clean bits set, and all protected intervals matching. Both
automount processes were resumed and their live state verified.

Three stationary raw samples will establish neither phone-axis mapping nor
stock rotation. A later captured six-face test must hold display up/down,
top up/down and left up/down for three seconds each, then bind the observed
permutation/signs. Sensor publication stays disabled until that evidence.

## Remaining acceptance

1. USB unpublished lifecycle and read-only recovery passed. The corrected
   TWI1 mux lease now obtains MPU identity and one real sample; retry cadence,
   three samples and orientation remain pending. Launchd-directed shutdown
   completes sync/unmount but native reset still hangs. Require reliable
   automatic recovery before further unattended restart trials; see
   [Chapter 113](113-pinephone-restart-and-boot-space.md).
2. Supply an original concrete native controller, stock-family initialization,
   bounded PTP+Mux description and complete async client teardown. Keep its
   owned work loop alive through function-driver cancellation and termination.
3. Bring up MUSB peripheral clocks/PHY and EP0, then finite bulk PIO. Apply the
   USB address only after the real status handshake; preserve stock family
   setup/reset/suspend/resume and exactly-once request completion.
4. Observe real host enumeration, ten reset/replug cycles, ordinary pairing,
   ProductVersion 3.1.3, sustained syslog and hash-identical AFC retrieval of an
   accepted photo. Stock 7E18's absent screenshotr service is a separate gate.

The [controller ABI](drafts/7e18-usb-controller-abi.md),
[publication/lifetime ABI](drafts/7e18-usb-publication-abi.md) and
[feasibility plan](drafts/7e18-usb-wifi-feasibility.md) retain the static evidence
and primary hardware references. There are zero Apple userland text changes,
no signature or pairing bypass, no CPU clock change, and no M68/N45 volume
writes in this work.

A frozen read-only 1.1.4 QEMU regression reached root, AES, BOOT_TIME and the
display client, then recorded `MACH Reboot` at 82.9 seconds after an explicit
UART token at 75 seconds. Its backing disk hash was unchanged. The first
60-second-token run lacked the clean-reboot marker; neither run is a new
physical or Camera acceptance.

The next temporary diagnostic adds a read-only MUSB preflight. It logs the
actual bus/PHY gates and resets before reading the documented unindexed
controller/PHY latches; gated hardware is not accessed. It changes no clocks,
PHY routing, connection state, interrupt latches or FIFO contents. The
source is original and the register provenance is the pinned primary Linux
A64 DT/CCU and sunxi MUSB definitions linked in the controller draft.
Its real CCU preflight observes the OTG and PHY0 clocks/resets disabled and
therefore skips controller access. The
[bounded peripheral bring-up plan](drafts/7e18-musb-peripheral-bringup.md)
identifies the next unpublished lease and its conflict/restore acceptance
before PHY routing, EP0 and real enumeration. This research did not change
hardware clocks or establish laptop pairing.

The original clock/reset lease now passes actual C fault fixtures and the
freestanding ARM build. It changes only the OTG/PHY0 masks through caller
operations, verifies readback, restores backwards and retains prerequisites
on failure. All modeled ambiguous applied/unapplied writes and failed cleanup
reads/readbacks recover through explicit retry. Device-map operations, IRQ
serialization and exclusive native peripheral ownership remain unbound. It
has not run on the phone and does not activate from normal boot.
[Software lease evidence](../validation/pinephone-usb-clock-lease-2026-10-05.json).

## 7 October: native clock binding preparation

The original `clock_native.c` binds the lease to Device-mapped CCU access
and saves/restores native IRQ state around shared-register updates. Its
explicit diagnostic runs two acquire/observe/restore cycles, rejects occupied
or conflicting fields and leaves PHY configuration, soft-connect and service
publication untouched. Mapping and IRQ-state fixtures pass, including failed
controller mapping after acquisition and complete CCU restoration. The ARM
object is freestanding. Physical execution is pending; these checks do not
establish enumeration.

Unattended work and manual follow-ups are recorded in
[UNATTENDED-REPORT.md](UNATTENDED-REPORT.md) and [OWNER-TODO.md](OWNER-TODO.md).

## 7 October: physical clock lease

The explicit `iphone313-emmc-usb-clock2` trial passed two real native
acquire/observe/restore cycles. Both returned CCU bus/PHY/reset words to
`00004702/00000000/00004702`, with no retained ownership, publication or
soft-connect. The controller latches read POWER `20`, DEVCTL `80`, ISCR
`40000000`, PHYCTL `2`, route `1`. These reads establish accessible hardware,
not a working PHY or USB device.

After diagnostic cleanup the early watchdog returned to eMMC Jumpdrive
automatically through RTC F in 58.884 seconds. The outer 120-second pet lease
was enabled but its expiry was not exercised. Production watchdogs remain off.
UART was exclusive through recovery and was released before storage checks.
[Execution and scoped regression evidence](../validation/pinephone-usb-unattended-2026-10-07.json).

The new 1.1.4 QEMU root/AES/display-client/reboot checks pass with no panic
and identical read-only backing-window hashes. `BOOT_TIME` was absent even
with a 135-second settle; the older broad checker remains false, so this is
not a fresh full-userland or Camera acceptance.

## Disconnected stock-family publication

The original controller now supplies the complete native suffix behind exact
code/vtable guards and the real family command gate. It admits only the measured
PTP+Mux FS layout, with real descriptor prepare/complete ownership and deferred
packet completion. Nonzero native timeouts reject until a scheduler is bound.
Disconnect cancels queues but retains published stock children and their loop;
whole-controller teardown remains unproven.

On the physical phone, the disconnected trial reached ordinary family start,
registered `AppleUSBDeviceMux`, then registered PTP. PTP arrived after the local
thirty-second polling window, so descriptor admission was not observed. The
120-second outer pet lease stopped pets while XNU was still running and returned
to eMMC Jumpdrive automatically in 153.99 seconds; UART closed cleanly and
automount resumed. An eighty-second local poll candidate stays within this same
outer bound. No PHY changes, soft-connect or Apple userland text changes occur.
A diagnostic synthetic serial has not yet been aligned with lockdownd identity.
Pairing and laptop USB enumeration are not established by function registration.

The combined tree passes 65 CTests and 715 Python tests with no skips; those
include the separate QEMU helper's synthetic tests. The focused diagnostic
fixture covers both local windows, invalid budgets and retained failed cleanup.
[Publication evidence](../validation/pinephone-usb-publication-2026-10-07.json).

The second eighty-second diagnostic localized an ordering gap: the family
planned endpoints, then its speed `-1` path disconnected and aborted empty
EP0. The unavailable diagnostic flush invalidated the plan. The real transport
must still quiesce hardware before cancellation; its failure rules are preserved.
Only the disconnected diagnostic, which never owns a FIFO or admits a request,
now accepts a provably empty EP0 abort without an operation.

The third diagnostic, `iphone313-emmc-usb-publish8`, passes physical stock
PTP+Mux admission: the plan hook succeeds, empty EP0 abort succeeds, and the
family emits the validated 62-byte configuration with five pipes. It remains
disconnected and recovers automatically in 154.033 seconds, releasing UART
and resuming automount. Protected recovery verifies 12 regions and 337 boot
files, preserving M68/N45 and the entire 7E18 window. The combined workspace
passes 65 CTests and 718 Python tests, zero skips. Real PHY/PIO and laptop
enumeration are the next gate.

The [identity and pairing study](drafts/7e18-usb-identity-pairing.md) identifies
stock lockdownd's synthetic-input hash path. Query its actual identity before
aligning the original USB description and performing ordinary pairing. The
diagnostic identifier is not yet a verified match; no pairing override is used.
