# 109. iPhone OS 3.1.3 Stage 4 and physical boot selector

On 3 October 2026, the exact 7E18 profile completed its bounded Stage 4
display/input path and the visible selector executed on the physical PinePhone.
The accepted scope is precise: QEMU captures the English lock screen, a
successful slider transition and the stock home screen; the phone executes the
real panel, Home, GT917S and original Z2 consumer paths with a bounded synthetic
Home/slider replay. The unattended hardware session did not capture a panel
photograph or a human finger interaction.

The [compact record](../validation/pinephone-iphone313-stage4-selector-2026-10-03.json)
pins the build, media, selector, UART and protected-region evidence.

## Isolated media, English and rollback

Before changing the software-renderer setting, the complete isolated 1 GiB
3.1.3 window was copied to
`work/continue-7e18-stage4-20261003-001/physical-stage4-owner1/rollback-1g/iphone313-before.img`.
Its SHA-256 is
`6cdcddd2b5cf25d23568824fec94eefd907c47a5eeef92749e5f5f2bb9596624`.
The installed candidate window is
`8aa56355a9865a0413f9551f98ad2e560726979059e7d243787f06fcee903ca3`.

The initial German `Notruf` label came from missing language preferences in
the seeded root/data state. The private 3.1.3 data volume now carries
`AppleLanguages = ["en"]` and `AppleLocale = "en_US"` in the mobile and root
global preference domains. The only root file changed for rendering is the
SpringBoard launchd plist, which selects the stock software renderer. No Apple
executable or signature is changed.

## Local activation boundary

The 7E18 activation candidate is runtime/kernel-side and exact-build guarded.
Only the exact process name `lockdownd`, querying the exact `hw.machine` OID,
receives the synthetic `iFPGA` response needed by the stock local path. Every
other caller receives the stock `iPhone1,1` identity. SpringBoard's activation
cache change is in writable process data. Device-tree identity and signed text
stay unchanged. The runs use no network, Apple/carrier service, real device
identity, FairPlay change or signature bypass.

[Legacy-iOS-Kit](https://github.com/LukeZGD/Legacy-iOS-Kit) was reviewed as a
historical reference. Its firmware-patching route was not used because this
acceptance permits only private-data or in-memory state.

## QEMU UI and physical input path

The final QEMU replay injects ten bounded contacts through the native
diagnostic input variable and original Z2 consumer. Captured guest pixels show
the English lock screen before the slide, the transition, and the home screen
afterward. The diagnostic variable returns to zero and the logical disk hash
does not change.

On the phone, the normal guarded profile initializes the real GT917S as
`39313753`, validates its 720×1440 configuration and starts the original
`AppleMultitouchZ2SPI` consumer. The diagnostic replay records Home usage
`0x40` down/up and 14 acknowledged Z2 frames for the slider path. Original
display surfaces reach the physical scanout pipeline and the run returns to
Jumpdrive without panic. These are physical execution and consumer-delivery
results; the replayed contacts are synthetic and do not prove a human finger.
The final production profile disables the diagnostic replay.

## Visible selector

The originally accepted physical selector combines the original menu/run/render code with the
pinned NuttX panel implementation. It reads Volume from A64 LRADC and Power
from the AXP803 PEK status, cleans the display cache on every published frame
and pets the watchdog. Selection crosses reset through A64 RTC
`GP_DATA_REG0`; the record includes magic, code, complement and tail bytes.
U-Boot consumes it before loading a profile.

The installed router checks the exact size and hash-checked FIT before booting
the menu. It verifies all three guarded profile hashes, arms a failure record
before either the menu or a selected profile, and uses the reviewed Jumpdrive
script for recovery. Staging changes only microSD `/boot.scr` plus AHVBOOT
`/selector/applehv-selector.itb` and `/selector/report.json`. AHVBOOT's own
`/boot.scr` remains byte-identical to its pre-trial version.

The clean unattended phone run observed:

| Event | Seconds |
| --- | ---: |
| Router started | 5.511 |
| FIT hash accepted | 5.608 |
| Visible-menu backend started | 6.587 |
| 3.1.3 default selected | 18.636 |
| Guarded 7E18 profile loaded | 22.054 |
| Original display path active | 23.687 |
| launchd | 44.974 |
| One-shot Jumpdrive recovery | 204.703 |

The run contains one menu start, one validated `3` choice, three U-Boot passes
and zero panics. It proves the twelve-second default and recovery route on the
phone. Manual Volume/Power selection remains unrecorded.

On 5 October the owner reported rows blinking during redraw. The replacement
backend renders into a distinct back buffer, copies only changed selection rows
and countdown/status regions, and performs no draw or publish on an unchanged
tick. Watchdog servicing remains independent of present. The actual C host
fixture verifies 13 presents over 750 countdown waits and three presents over
99 waits in its interaction case, with front/back equivalence and padding intact.
A pinned NuttX cross-build passes the Image/ELF/gzip extent checks. The candidate
was installed and executed on the real panel. On 5 October the owner answered
“It works!” after the flicker/Volume/Power invitation; that is owner acceptance
of this back-buffer step. The requested title and background refinement follows
as a separate change.
UART records menu entry and selection of `3` after 12.56 seconds, followed by
the accepted previous 7E18 profile. Capture ran without an expiry during
the hand test and closed with acknowledged UART release after Jumpdrive returned. This installation changes only SD `/boot.scr` and AHVBOOT's
selector FIT/report, with verified originals kept on the host. The relocated
driver profile has not been staged. Full read-only recovery completed: 7E18
root/data and the owner-tested M68 data are clean. N45 root/data, both legacy
roots, GPTs and boot prefixes match. M68 data and its enclosing window changed
between the earlier baseline and the owner's legacy Camera trial. They were
preserved without repair; the current readback is the next protected baseline.
The first comparison failure is retained, and no claim of whole-media identity
is made for that interval. Automount resumed when the audit ended.
The [software build record](../validation/pinephone-selector-damage-build-2026-10-05.json)
pins the actual fixture counts, preserved NuttX inputs and prepared selector FIT.

## Owner-requested title and plain background

The follow-up title is `PinePhone iOS`, centered at scale seven with a 539-pixel
extent and 90/91-pixel horizontal margins. The C fixture checks its fit. The
selector renderer no longer draws the square logo. The second strange shape
was not a menu primitive: the pinned NuttX display example enabled two extra
DE2 UI channels containing its demonstration circle and square. The backend
now disables both channels and commits the base channel alone before drawing.
Failure follows the existing recovery route rather than reporting a clean
background.

The rebuilt selector was staged as the same three verified boot files, with
exact originals retained in
`work/owner-feedback-20261005-001/physical1/selector-rollback1/`.
UART records `PinePhone iOS selector: base layer only` and selection of `3`.
This is physical backend execution; the owner has not yet visually accepted
the new styling. The subsequent isolated RAM trial stalled before XNU, as
recorded in [Chapter 115](115-7e18-native-driver-regions.md). Its failure is
not attributed to a completed operating-system boot or to the previously
accepted back-buffer selector.

## Storage and final state

Read-only hashes taken before and after the selector match for N45 root/data,
the physical GPT headers, the full M68 1 GiB window and the full 3.1.3 1 GiB
window. Neither M68 nor N45 was written. Root/data partitions were unmounted
during staging, both Jumpdrive LUNs were detached after verification, and the
phone was left at its Jumpdrive shell. Host automount is resumed outside active
hardware runs.
