# 85. Local setup state and native backlight

29 September 2026. Target: owned PinePhone running the N45AP/iPod touch
4A102 userspace on original XNU. This chapter records the narrow local
setup-state exception in [AGENTS.md](../AGENTS.md), followed by the display
power experiment. It does not establish an iTunes USB exchange, Apple service
activation, DRM support, or an iPhone/M68AP result. All private disk images,
ark files and screenshots stay in ignored `work/`.

## Isolated QEMU setup-state change

The source was the pinned clean PinePhone QEMU card. Its data partition was
copied byte-for-byte to `work/native-setup-power-20260929-001/data-before.hfs`
(SHA-256 `557ac3a1b7e1ce36055651fddf4493d98b489787c6f10b03811360323db80f97`).
The original `/root/Library/Lockdown/data_ark.plist` was separately saved as
`data_ark.before.plist` (SHA-256
`8e45d724ff9c6c373dbaf4452259ec45dd71c7d38638c84e0d0e68f5a8c5fedc`).
No root-volume file was changed.

On a disposable data-volume copy, the stock XML plist retained every existing
key and value except that `-BrickState` changed from true to false; it gained
`-iTunesHasConnected` true, matching the stock 4A102 iPod setup transition
previously measured in [Chapter 25](25-legacy-device-setup.md). The new ark
SHA-256 is `4e7eda37538ba17d69cd5d9da43241ecd35908bbaebc0fafcaa10f12d523821a`.
The HFS file remained owned by UID/GID 0/0 with mode 0644. The changed data
image SHA-256 is `fc5a458a7dea933e4c3ab5e84cf1b61674511a5fde454e033c8aa60922410a1a`;
read-only `fsck_hfs -fn` exited 0. The untouched original data image and
original ark are exact rollback copies. The QEMU card was a separate reflink,
and QEMU used `snapshot=on`.
After the QEMU runs, the cloned card's root-partition SHA-256 remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`
and its data-partition SHA-256 remained the staged value above.

The bounded QEMU boot reached launchd `BOOT_TIME` without a panic. At 55 s its
scanout showed the stock Earth-wallpaper lock screen and “slide to unlock,”
where the unseeded card had shown “Connect to iTunes.” Its ordinary idle path
later submitted a black frame. This validates the iPod-class local setup
gate in the PinePhone QEMU configuration; it does not prove the home screen
is usable or that the same state works on the phone.

The [local setup work-copy tool](../scripts/seed_pinephone_local_setup.py)
requires a regular-file 512 MiB data-volume copy, refuses an existing output
directory, checks fsck before and after, preserves an exact original image
and ark, verifies the changed ark's owner/mode and readback, and never opens a
block device. A separate run against the latest clean post-button phone data
copy (SHA-256 `dc6148ba019f95ae959ce186706a027e558a3dc68859905bae310197de9d2ace`)
produced a clean candidate (SHA-256
`3d297d63fe0c60132397d564fe0b34e6df5fad75cd0d09ce71460106f598e0d3`)
and its own rollback copy under
`work/native-setup-power-20260929-001/phone-data-clone-seeded/`. Both full
read-only fsck checks exited 0. QEMU reached the lock screen with this exact
phone-data candidate. The physical staging and outcome are recorded below.

## SpringBoard blank and PinePhone backlight

The original [LayerKit caller capture](59-native-display-service.md) shows
`SBAwayController dimTimerFired` calling `LKPurpleServerSetScreenBlanked(1)`.
The provider then receives a null-surface, opaque-black swap. The new display
service keeps presenting that frame before it changes the lamp, so the
scanout remains coherent. A later non-null swap restores light only after
its image reaches the Device-mapped 720×1440 scanout.

The board's [NuttX LCD sequence](64-pinephone-nuttx-lcd-build.md) supplies
the register contract: R_PRCM APB0 gate/reset for R_PIO, PL10's PWM mux,
R_PWM channel-zero control and 1199-cycle period, plus PH10 backlight enable.
The native service starts at 500 permille (`SBBacklightLevel` 0.5), sets PWM
duty to zero and PH10 low on blank, and restores 500 permille and PH10 high
after wake. The original pixel-dimming stage remains in SpringBoard. Direct
propagation of an IOKit logical brightness setting to PWM still needs a
measured call trace; the current code does not claim that step.

In the seeded QEMU gate, PWM control/period were `0x5f/0x04af0257` with PH10
high at the visible screen, `0x0f/0x04af0000` with PH10 low at the idle-black
screen, then `0x5f/0x04af0257` with PH10 high after a Power HID tap. UART
recorded backlight-off at swap 75 and wake at swap 76. QEMU screenshots
confirmed the lock screen before blank, black scanout during blank, and the
lock screen again after Power. No panic occurred. QEMU models these register
values, not physical LED light; the phone acceptance remains separate.

The first QEMU backlight attempt failed because the R_PIO APB0 gate/reset was
off: PL10's configuration stayed at reset value `0x77777` despite a write.
The revised sequence enables the gate/reset before changing PL10 and verifies
the mux readback. This matches the earlier standalone NuttX physical finding.

The original 4A102 address bindings used for this module are now in
[`pinephone_4a102_bindings.c`](../platform/native/pinephone-xnu-display/pinephone_4a102_bindings.c).
Compiling that source and linking it with the public display object reproduced
the exact 8,300-byte phone module (SHA-256
`7b0b1e33618096e1d8218db7705085bd70f223d8a7befd780a107759911dc246`).

## Physical run

Jumpdrive USB was not attached, so the exact full host-side rollback copy was
matched to the live phone by SHA-256 over Omega UART. Its pre-run data SHA-256
was `dc6148ba019f95ae959ce186706a027e558a3dc68859905bae310197de9d2ace`;
root was `a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Both had been checked read-only, and the data volume's clean bit was set. The
offline edit changed exactly 13 512-byte sectors, each saved as a rollback
file on AHVBOOT and verified after write. The full original data image and ark
were preserved on the host. The staged live data volume then hashed exactly
to the QEMU-tested candidate. The kernel changed in one 512-byte sector; its
old image and the old display module were saved under
`/native/rollback-setup-backlight-20260929/` on AHVBOOT. Every boot file was
verified by full SHA-256 after staging.

The first one-shot boot returned safely to Jumpdrive before XNU because the
guarded U-Boot script still required the old `0x1a80`-byte display module.
[`build_pinephone_display_boot_script.py`](../scripts/build_pinephone_display_boot_script.py)
changed that one size guard to `0x206c`, regenerated the CRC, and kept the
script exactly 2,470 bytes. Its old image was added to the AHVBOOT rollback
directory. The second one-shot boot loaded XNU and the original
IOMobileFramebuffer client.

At 8 s, physical UART readback showed backlight level 500, PWM control/period
`0000005f/04af0257`, and PH10 high. At 59.5 s, the original UI submitted its
screen-blank frame; readback showed level 0, PWM duty 0 (`1000000f/04af0000`),
and PH10 low. The new source frames had about 271,000 nonzero RGB bytes,
versus about 36,000 on the old iTunes-screen phone runs. This is strong
evidence that the local setup state changed the original UI; there was no
human visual check of this physical run, so the exact displayed artwork
remains unconfirmed. QEMU with the same data showed the Earth lock screen.
The dim stage remains in SpringBoard's pixel submissions, but a visible dim
on the physical panel was not separately measured. The current module uses
the fixed stock `SBBacklightLevel` of 0.5 on wake; mapping later logical
brightness changes to PWM remains unverified.

The UART clean-reboot token was sent at 210.2 s; the BSD clean-reboot thread
fired at 212.2 s, the display restored level 500 during shutdown, `MACH
Reboot` appeared at 218.3 s, and Jumpdrive returned at 219.8 s. There were
zero panics, queue-full messages, and failed storage requests. Jumpdrive
reported battery 29% before and after the run on the present USB port; this
short, charging comparison cannot establish locked-versus-screen-on drain.
The post-run data clean bit was set (`0x80000100` volume attributes). A full
512 MiB data-volume copy over UART hashed to
`6ef2d33b8d62696e4421e65a6083a8f7e38093d45c6d253236db13bf528d3998`,
and read-only `fsck_hfs -dfn` exited 0 with “appears to be OK.” The root hash
remained unchanged. The phone is back in Jumpdrive with the one-shot selector
consumed to `D`.

### Automatic wake and battery-current probe

A separate, build-flagged diagnostic timer delivered a one-poll Power HID
press/release about 60 seconds after the native button service started. The
permanent timer has no automatic button injection. The QEMU event gate saw the
original UI blank at 46.7 s (PWM duty zero, PH10 low), the HID down/up, and
the wake at 90.3 s (PWM duty 599/1199, PH10 high). Its screenshot showed the
stock lock screen again, with no power-off overlay. A longer four-poll press
had opened that overlay, which is why the physical diagnostic used one poll.

On the phone, the original framebuffer client attached at 34.5 s, blanked
at 59.1 s, and the same diagnostic HID press/release woke the display path at
89.6 s. It blanked again on idle, and the UART clean-reboot token returned it
to Jumpdrive at 219.2 s. There were no panics, full storage queues or failed
storage requests. This proves the original client, synthetic HID wake, native
PWM/PH10 register transitions and clean restart on hardware. No one observed
the physical panel during this diagnostic, so the lit lock-screen image and
visible dim stage are still to be checked by eye. The earlier physical
Power-button test on the Connect-to-iTunes screen did show wake and sleep.

The [AXP803 datasheet](https://files.pine64.org/doc/datasheet/pine64/AXP803_Datasheet_V1.0.pdf)
defines read-only battery voltage registers 0x78–0x79 at 1.1 mV per count,
charge current 0x7a–0x7b and discharge current 0x7c–0x7d at 1 mA per count.
The optional `--battery-power-probe` build sampled those registers and PH10
every 100 button polls; production builds omit the code. On the same USB
connection, immediately before wake with PH10 low the battery was charging
at 168–169 mA. Immediately after wake with PH10 high it was discharging at
19–22 mA. When SpringBoard blanked it again, charging returned to 165–170
mA, later holding near 169–172 mA. That is about a 185–190 mA swing in
*battery current* between adjacent dark and lit samples. It is not a direct
measure of panel-only current: UI activity and the USB charge controller can
also change. The first dark samples were only 77–80 mA charge before rising,
so a long-duration energy comparison would still be useful.

The exact battery-probe QEMU build reached the original framebuffer client,
but its slow run did not reach idle blank within the 360-second host-time
gate. The shorter Power diagnostic had already passed the QEMU blank/wake
gate, and the new PMIC reads were then verified in the bounded phone run.
The diagnostic timer has an exact AHVBOOT rollback; it is not part of the
permanent boot bundle.

Jumpdrive reported 29% and 3.745 V before and 29% and 3.747 V after the
battery-current run, with the battery charging. The percentage resolution
cannot resolve the short lit interval. A full 512 MiB data copy taken over
UART before USB host attachment hashed to
`60582244964ca7c4ae0d7a2896d1c9566aeee9622450573845a4fdc823ac5d8f`;
the volume clean bit was set and read-only `fsck_hfs -dfn` exited 0. The root
partition still hashed to
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
The permanent timer was restored from its hash-checked AHVBOOT rollback copy
(`b9c52d0b6a31b6578d82d03f5964d628d1ce2ce1c867badcd3098f47a98a9b40`).
Read-only Jumpdrive checks found the kernel and display module at their pinned
hashes, the data clean bit set, and the one-shot selector at `D`.

### Physical lock screen and presentation gap

A build-flagged scanout diagnostic sampled one pixel per 4×4 guest block from
the centered, 2× panel image and emitted an 80×120 RGB332 thumbnail over UART.
The [decoder](../scripts/decode_pinephone_panel_thumbnail.py) rejects missing,
repeated or malformed rows. The no-flag binding still built the exact
8,300-byte permanent module (SHA-256
`7b0b1e33618096e1d8218db7705085bd70f223d8a7befd780a107759911dc246`).
In QEMU the original client submitted the Earth lock screen, and all 9,600
decoded thumbnail pixels matched the QEMU scanout screenshot after identical
RGB332 quantization. This gated the diagnostic phone run.

The phone emitted all 120 rows of the same Earth lock screen at its fourth
presented frame. The wallpaper portion was identical to QEMU at all 5,360
sampled pixels; 9,314/9,600 pixels matched overall, with clock/status text
accounting for the difference. These private screenshots and disk images are
under `work/native-panel-thumbnail-20260929-001/`, not committed. The phone
returned to Jumpdrive by UART clean reboot with zero panics or failed storage
requests. Its post-run data copy SHA-256 was
`0f334dcda2dce7a21a9e7deb4b76b024df5906b82dd603e5b4b2d39cfddc5761`,
clean bit set and read-only `fsck_hfs -dfn` exit 0; root remained unchanged.
The diagnostic kernel, display module and guarded script were then restored
from hash-checked AHVBOOT rollback copies.

On a second, unmodified permanent-bundle boot the owner directly saw “slide
to unlock” on the PinePhone panel and the Home double-tap media controls.
Power-button presses reached the original HID client and coincided with
backlight-off to level-500 wake transitions. The run cleanly rebooted to
Jumpdrive without human intervention. The post-run data copy SHA-256 was
`f02eb848420e185536bfca54707f80c39e0c32c4ae9e106dbcc4729dd5d7873d`,
clean bit set and read-only `fsck_hfs -dfn` exit 0; root remained unchanged.
This establishes the post-setup lock screen on the physical panel, not merely
in QEMU or a framebuffer readback. Home-screen unlock and touch interaction
remain separate work.

The diagnostic scanout luminance stayed near 1.86 million (9,600 sampled
pixels, RGB-channel sum) for the visible lock frames, then jumped to zero on
the black swap. It did not show an intermediate pixel-dimming stage. The
permanent PWM implementation only applies 500 permille for lit frames and
zero for a blank frame, so visible intermediate dim still needs the original
SpringBoard/GraphicsServices brightness call traced and mapped to PWM.

## Logo-only physical boot, 29 September 2026

The next visual bundle keeps the stock-format post-setup data volume and
replaces only the early diagnostic screen and display-service default pattern.
The initializer removes its RGB/text pages and uses graphics-mode boot
arguments paired with its A32 handoff. The U-Boot selector script remains
2,470 bytes, routes output to UART, and loads a private centered logo into
the 320x480 default surface. The native display service preserves those
pixels until SpringBoard supplies its own frame.

QEMU's first screenshot is the Apple logo on black. The original framebuffer
client attached and the normal blank occurred without a panic. On the phone,
the first two scanout checksums matched QEMU (`nonzero=840`, `mix=b28d9ba1`),
the framebuffer client attached at 35 seconds, and the guest blanked at
57 seconds. UART clean reboot returned to Jumpdrive at 157 seconds. The full
post-run data copy was clean (`fsck_hfs -dfn` exit 0), its clean bit was set,
and the root hash was unchanged. No one watched the panel during this run;
direct confirmation that the logo stays visible through the transition is
still pending. This bundle retained the old immediate 500-to-zero blank.

## Timer-driven fade at SpringBoard blank, 29 September 2026

QEMU breakpoints on `GSEventSetBacklightLevel`,
`GSEventSetBacklightFactor`, `IOHIDDisplaySetLogicalBrightness`,
`IOHIDDisplaySetBrightness`, `IOHIDDisplaySetBrightnessFactor`,
`NXSetAutoDimBrightness`, and `NXSetScreenBrightness` did not fire in a
complete original-client lock-to-blank run. A separate LayerKit
`screenBlanked(0)` breakpoint did fire, so the userland breakpoint route
was active. This narrows the observed path but does not prove that SpringBoard
never uses those functions in other states. The reliable boundary here is
its null-surface opaque-black swap, already handled by the native service.

On that swap the service now retains the last visible scanout and walks the
PL10 PWM from the normal 500 permille to 50 in ten timer-driven steps over
30 software-frame ticks. It then fills black, synchronizes scanout, sets PWM
duty zero, and deasserts PH10. Other display kicks cannot advance the fade.
The existing first-image wake path restores 500 permille after a new surface
is copied. The 2,470-byte guarded U-Boot script now checks the fade module's
8,416-byte size; all other guarded loads and CRC constraints stay pinned.

The original QEMU framebuffer client reached lock, fade, blank and an
injected Power wake. QMP readback showed PWM zero/PH10 low when blank and
PWM 500/PH10 high after wake; the screenshots changed from black to the lock
image. The physical trial recorded PWM 500, 450, 400, 350, 300, 250, 200,
150, 100, 50, then zero with PH10 low. The fade began at 58 seconds and
blank completed at 61 seconds. A serial clean reboot returned to Jumpdrive
at 157 seconds, with no panic or storage request failure. A later backlight
wake was caused by shutdown client teardown, not a Power press. No one
observed the panel during this trial, so subjective smoothness remains to
be checked. Exact prior kernel, display module and script are in
`/native/rollback-logo-fade-20260929/` on AHVBOOT; all staged file hashes
matched the pinned outputs. The full post-run data copy has clean bit set
and `fsck_hfs -dfn` exit 0; root SHA-256 remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`.
Battery read 35% before and 34% after the short USB-powered trial.
