# 116. Owner feedback: production input, power and display

The owner accepts the back-buffer selector and Volume/Power behavior. On
5 October 2026 they also report unsolicited Camera input on 1.1.4, absent
battery UI on 3.1.3, a legacy shutdown hang and smoother 1.1.4 animations.
They request a plain selector headed `PinePhone iOS` and authorize unattended
work. These follow-ups have separate hardware gates. The
[compact record](../validation/pinephone-owner-feedback-2026-10-06.json)
distinguishes source, ARM fixtures, QEMU, staging and owner acceptance.

## Manual Camera input on 4A102

The persisted M68 profile29 embeds camera module22, including the private
`ui_replay.c` diagnostic. Its timer sends a Home event, unlock drag and Camera
tap after roughly sixty seconds. This explains the reported unsolicited
unlock/open behavior. The original code is retained as historical trial input.

The [manual policy](../platform/native/pinephone-xnu-input/camera_manual_input.c)
exports the same start/stop interface without scheduling a timer or producing
HID events. The
[source builder](../scripts/build_pinephone_m68_manual_camera.py) checks the
accepted full report, profile and every recorded source hash, rebuilds the
original module from source and requires its accepted SHA-256 before replacing
only that policy object. The 19 original source records are recovered from
their matching historical commits/private files; additional header hashes
are retained separately. Reusing today's larger shared source was rejected
because it exceeded the old slot. No Apple code is redistributed.

The original rebuild is 31,896 bytes with accepted SHA-256
`8b8d5c8f6a85ec6cfa0900b5626f020d2740ed01a3268dfccd2c11e112192409`.
The new module is 30,328 bytes, SHA-256
`8cd20bd5afc618e09cfa827c56b98c8265992e903ee54079073bdd0b0c83eebc`.
Its entry and BSD cleanup addresses stay identical. Full adapted kernel and
timer are byte-identical before the independent halt change. Guarded
replacement changes only the owned audio payload and its loader length;
stale payloads, hooks and out-of-slot entries fail admission.

The QEMU regression runs with an immutable logical card and volatile COW
storage. It reaches root, both AES checks, `BOOT_TIME` and `MACH Reboot`, emits
`manual input only`, sees no UI-replay marker and leaves the card unchanged.
This establishes the software boot/reboot coverage. On 6 October the owner
also accepts the isolated M68 trial: no automatic unlock/Camera beyond the
old replay point, battery/charging, manual Camera and complete Power-slider
poweroff. Continuous UART covers the entire hand test. The production boot
files still await promotion; the accepted trial uses volatile data writes.

## Stock shutdown to original final halt on 4A102

The accepted M68 and N45 `PEHaltRestart` adapters handled restart operation 1
but returned operation 0 to the old Samsung platform shutdown. Exact stock
inspection traces `RB_HALT` through BSD sync/unmount and `CPU halted` to that
operation. It provides a concrete missing native final-halt route; no owner
UART yet establishes whether legacy Camera cleanup adds another failure.

The [guarded builder](../scripts/build_pinephone_4a102_final_halt.py) verifies
the complete accepted adapted kernel, timer and storage images, original
build identity, callable prefixes/ISA, existing dispatcher branch, prepared
mapping-pointer locations and the empty timer hole `0xc06d7c00..0xc06d8000`.
The original Thumb adapter uses that hole: 900 bytes for M68 and 724 for N45,
avoiding the nearly full input module. Only operation 0 enters the new helper; all other operations
retain the accepted dispatcher and arguments. M68 and N45 use separately
verified drain and RSB addresses; the RSB byte helper is ARM, not Thumb.

The first 620-byte candidate handled final halt but did not join Camera/USB
cleanup for the manual Power slider: its old camera wrapper was called only
by the diagnostic reboot listener. That candidate is superseded and uninstalled.
The final M68 candidate also redirects the exact guarded stock BSD entry into
an original pre-shutdown bridge. It invokes the accepted gated Camera/USB
wrapper while scheduling is available. Only that wrapper's successful tail
call, retaining an exact owned return address, can enter the unchanged stock
body after the separately guarded eight-byte entry stack contract. A foreign
or failed recursive entry, or masked IRQs, refuses shutdown and poweroff.
The native final-halt helper additionally requires successful bridge admission.
This occurs after the stock reboot syscall's existing authorization, which
is unchanged. The accepted N45 profile has no native Camera module; it keeps
its BSD entry and receives only the independent final-halt helper.

Stock shutdown and successful camera cleanup precede M68 final halt. The authoritative
native storage drain runs with IRQs enabled. Only after drain success does
the helper exclude the battery poller during its bounded RSB read/modify/write,
preserve OFF_CTRL bits and request bit 7, and disable the owned panel light
bits. Failure performs no invented successful transaction. A register write
is a request, not proof of poweroff; the final log records error/drained/requested.
If power remains after the one-second board-counter grace, the helper reports
that poweroff did not complete; a software iteration cap also bounds a stopped
counter. It never substitutes restart for poweroff. The runtime watchdog and
CPU clock do not change.

All eight guard/ARM tests pass in the existing Unicorn environment. They
execute the compiled original adapter, check drain before IRQ masking,
preservation of unrelated bits and r9, successful OFF_CTRL `0x05 -> 0x85`,
failed-cleanup/drain/masked-entry/read-failure refusal and restart forwarding,
the pre-BSD bridge's argument/stack/high-register contract and foreign-caller
rejection, and the grace-period failure report.
System Python skips the optional ARM class; its guards still run in `make test`.
The stock `RB_HALT` QEMU trial reaches `CPU halted`, native drain 0 and
`error=-3 drained=1 requested=0`: its PMIC readback fails. That trial proves
the stock route and safe failure, not a successful PMIC request or physical
poweroff. Both QEMU modes preserve the backing card and report no fatal panic.

`m68-manual-halt-profile2/` composes the tested manual policy and final halt helper.
The shared stager's validation passes five changed M68 boot files and two
changed N45 boot files against the complete verified read-only AHVBOOT snapshot.
The isolated M68 trial now passes owner-confirmed physical poweroff. UART
reaches `CPU halted` and authoritative native `storage drain=0`; successful
PMIC cutoff prevents later logging. Do not require a post-cutoff message or
infer poweroff from drain alone. Full read-only recovery passes all 14 regions,
including unchanged M68/N45 data, both GPTs and the 7E18 window. N45
poweroff is also accepted by the owner, with continuous UART showing stock
halt and native drain 0. Its separate full read-only recovery likewise
preserves every protected region. Production promotion remains pending.

## Animation comparison and remaining optimization candidates

The accepted 7E18 display report pins exactly the shared `service.c`,
`display.c` and binding code checked here. Both builds already cache a surface
descriptor's mapping, use aligned packed-pixel loads/stores and avoid clearing
scanout on every frame. The 320x480 guest is doubled to 640x960, centered at
`(40,240)` inside the 720x1440 panel; this is not a full-panel rescale.
Each presented frame reads 614,400 source bytes and writes 2,457,600 pixel
bytes before descriptor/copy overhead. Both use this shared CPU present path.

7E18 explicitly selects QuartzCore's software renderer to avoid the evidenced
MBX2D null-context crash. The older Camera bitmap adapter consumes a different
LayerKit path. The heavier software composition is a plausible explanation
for the owner's comparison, but no matched physical frame timing establishes
the dominant cost.

There is a concrete mapping-policy difference to investigate first. The
accepted M68 kernel branches from `pmap_enter` into its original private
graphics-pool hook. Its source clears the 4A102 `VM_WIMG_IO` bit only for
physical pages in `0x58000000..0x58c00000`. The live display payload's first
13,112 bytes exactly reproduce the source-built module containing that hook;
the remaining display payload stays outside this comparison. Its bindings
also retire an exact old Device alias before using the graphics pool.
This changes mapping policy, separately from the counters and 64-frame
logging cadence.

The live 7E18 `pmap_enter` at `0xc006056c` retains the inspected stock entry:
the 16-byte prefix SHA-256 is
`c1bdf8ce4d3e41884383550e36bd2a6f4700142866c7f7d01aab5f13c857f7d7`.
It has no corresponding entry hook. That does not establish the actual
memory attributes of 7E18's IOSurfaces or explain the animation difference.
Static inspection also shows a different fifth-argument cache selector, so
copying 4A102's flags, pool bounds or entry contract would be unjustified.
The private `graphics-cache-compare.json` records both exact build checks.

The next useful work is to measure distinct displayed frames and split stock
composition, mapped-source read, panel expansion/write and present gaps with
the same 24 MHz counter. First inspect the 7E18 graphics pool, user/kernel
translations and aliases against its own WIMG definitions; then measure
source reads and UART occupancy before changing memory attributes or
diagnostic cadence. If panel writes
dominate, DE2 scaling at scanout can remove the fourfold CPU expansion without
writeback. If composition dominates, that alone will not resolve animations;
native acceleration needs its own inspected stock contract. Keep correct
buffer ownership and the six-entry camera queue. Camera speed implementation
remains paused, and CPU-clock changes require the owner's separate approval.

## Current hardware gate

The new selector styling is installed and its base-only backend executes on
the real panel. The first isolated enlarged-RAM trial stalls before XNU.
The [entry-table correction](115-7e18-native-driver-regions.md) is reproduced
and fixed in QEMU, and the [battery registry correction](86-pinephone-native-battery-and-power.md)
publishes in that corrected smoke boot. The battery-only 7E18 trial now has
owner acceptance for the icon, charging and full Power-slider poweroff, with
continuous UART and clean protected recovery. The corrected enlarged-RAM
trial now boots and passes the owner's touch, battery and Camera/Photos checks.
The owner also reports Power-slider shutdown and return to Jumpdrive; its
continuous capture has no halt marker, and a later shell probe confirms recovery.
All 14 read-only intervals then pass with protected storage unchanged and
automount restored. This volatile Camera photo does not test persistence.
Both legacy trials have owner acceptance and clean protected recovery.
The primary production profiles and all M68/N45 root/data regions
remain untouched by these trials.

UART from the failed run closed with acknowledgment; automount resumed.
A passive UART reader awaited the owner's reset without sending commands or
pausing automount, and has now closed with remote acknowledgment. Start a new
capture before another hand test. Post-staging recovery is complete after the
owner's return to Jumpdrive. The latest read-only check preserves the
owner-period M68 data and verifies all protected regions; automount is restored.
The enlarged-RAM UI/Camera acceptance is recorded separately from the first
failed trial. Ordinary restart in the relocated profile and production
promotion remain. USB enumeration and stock rotation are not completed.
