# 84. Native PinePhone buttons through the original HID service

The current 4A102 mapping is **Power → sleep/wake, Volume Up → Home,
Volume Down → screenshot**. Power blank/wake and Home were checked on the
phone; screenshot capture and automatic recovery extraction were added later
and physically checked in trials 16 and 18. Volume keys do not control audio
volume. [Screenshot behavior and gallery limitation](89-pinephone-screenshots.md)

The initial two button boots described below mapped both volume keys to Home
and showed the Connect-to-iTunes graphic. Later [touch trials](85-pinephone-touch-gate0.md)
reach original SpringBoard and confirm pinch. The initial button results and
test counts are retained as their dated evidence.

The N45 `AppleM68Buttons` class identity and inherited HID dispatch remain
in use. The pinned build changes only its `start` and initial-state vtable
entries. The original `start` enters its Samsung GPIO setup and did not
return during the PinePhone QEMU gate. The native
entry instead sets up a 40 ms kernel thread call and returns a service that
the original `IOHIDEventServiceUserClient` can open. The initial-state
method reports no buttons held, avoiding a read from uninitialized legacy
GPIO sources. The event callback calls the inherited
`dispatchKeyboardEvent` with Consumer page `0x0c`: usage `0x30` for Power
(the iPod hold/sleep-wake button) and usage `0x40` for either Volume key
(the iPod menu/Home button). These usages and the user-client path were
checked against the original 4A102 binary and SpringBoard's HID filter.

The AXP803 PEK status byte is read through the already mapped A64 RSB
controller; only the PEK rising, falling, short and long status bits are
acknowledged with write-one-to-clear. Both edges latched within one poll
still deliver a press followed by a release. Long-press status alone never
creates a synthetic hold; the PMIC can independently power off the phone on
a real long press. The LRADC at `0x01c21800` is polled with its IRQ disabled.
The live Jumpdrive tree declares Volume Up at 200 mV and Down at 400 mV on
channel 0, supplied by the 3 V ALDO3 rail. The A64's two-thirds reference
gives expected six-bit codes near 6 and 13, with bounded ranges on either
side of their midpoint. The register and PEK bit assignments were checked
against the primary [Linux LRADC driver](https://github.com/torvalds/linux/blob/master/drivers/input/keyboard/sun4i-lradc-keys.c),
[AXP20x MFD IRQ table](https://github.com/torvalds/linux/blob/master/drivers/mfd/axp20x.c),
and [PEK input driver](https://github.com/torvalds/linux/blob/master/drivers/input/misc/axp20x-pek.c).

The image builder accepts exact SHA-256-pinned input images, verifies both
original vtable pointers, refuses an existing output directory, and embeds
the native module only in the verified empty region of the timer image.
The phone image was reconstructed byte-for-byte from the prior kernel base
and documented display-sector patches; its SHA-256 matched the live
AHVBOOT file before staging. One kernel sector and six timer sectors changed.
Exact rollback files were copied to AHVBOOT before the write, and the live
kernel, timer, root and data hashes were checked after it. Root writes
remain disabled.

The QEMU gate used the original 4A102 framebuffer and HID clients. A
synthetic short Power tap sent through the same poller produced HID
press/release lines and switched the captured scanout from black to iTunes;
a second tap switched it back. On the phone, the native service logged
`rsb=1 lradc=1 poll=1`, SpringBoard opened its original HID client, and
the physical Power taps produced the corresponding `usage=30` lines. The
first wake submitted nonzero panel frames 9 and 10; the user confirmed the
iTunes graphic appeared, disappeared, then appeared again. In a separate
boot, the user tapped Volume Up and Down one at a time, and each tap
produced its own `usage=40 down=1` then `down=0` pair. Both boots were
ended with the UART-requested clean reboot and returned to Jumpdrive.

Both post-run read-only copies of the full 512 MiB data volume passed
`fsck_hfs -dfn` with exit 0 and the clean bit set. The root hash remained
`a2a4776df7602d41cd6e83e7b873ae4cfc0db30cff87303b6d608e520c01e17c`;
battery read 28% before and 27% after the Power run, then 26% after the
Volume run, while charging. The one-shot recovery selector returned to `D`,
and the staged files and rollback copies still matched their expected hashes.
Detailed captures are under private `work/native-buttons-20260929-001`.
The relevant public paths are
[`physical_buttons.c`](../platform/native/pinephone-xnu-input/physical_buttons.c),
[`native_buttons.c`](../platform/native/pinephone-xnu-input/native_buttons.c),
and the [hash-pinned builder](../scripts/build_pinephone_xnu_native_buttons.py).
