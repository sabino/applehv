# 111. Exact 7E18 native halt

AHV-035, updated 5 October 2026. The owner accepts clean Power-slider poweroff
after rebooting and choosing 3.1.3 in the selector. Continuous UART and complete
read-only Jumpdrive recovery confirm the final-halt candidate below. Camera
speed remains paused; USB device mode is now the main track.

## Two shutdown boundaries

Profile15's continuous reboot capture reaches launchd `reboot(RB_HALT)`.
Camera reports restored CSI, standby and intact guards, but power restoration
error `-7`, then panics before BSD unmount. No signing failure appears in that
capture. Its forced-reset data copy passes fsck but lacks the clean bit; the
bounded repair and actual saved photos are documented in
[Camera persistence recovery](110-iphone313-camera-port.md).

The camera work loop and input timer share RSB. Input already masks IRQs for
its PMIC transactions; Camera did not. The candidate masks CPU0 IRQs for each
bounded camera RSB transfer and restores the caller's mask on every exit.
This closes a confirmed serialization gap; its role in the observed `-7`
failure remains a hypothesis until the physical retest.

Camera restoration now retries each PMIC field at most three times with
genuine readback, logs PMIC/MMIO failure masks, and retains ownership on failed
cleanup. A later successful retry can release ownership. Permanent failure
still returns `-7` and prevents shutdown. No signing failure or cleanup panic
is suppressed.

Exact stock `_boot`, `_host_reboot` and `_halt_all_cpus` inspection establishes
that `RB_HALT` reaches `PEHaltRestart(0)` after BSD sync/unmount. The existing
native CPU dispatcher handles operation 1, restart, while operation 0 fell
back to the old platform. The candidate adds a guarded dispatcher for halt;
all other operations retain the byte-identical existing CPU dispatcher.

## Original native poweroff policy

The [separate exact-build binding](../specs/guest/halt-bindings.json) selects
only original kernel hash
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Before output creation, the builder verifies full kernel/storage/CPU-policy
hashes and all three callable prefixes. The flat kernel and separately loaded
modules have independent guards. Unknown builds, stale modules, changed
prefixes and an unexpected restart branch reject. Original numeric facts and
hashes are tracked; Apple bytes and derived images remain private.

At final halt, the native path requires IRQs available, completed pre-unmount
cleanup and no pending USB-budget restoration. It invokes the authoritative
storage drain, verifies existing PH10/PWM backlight ownership, disables those
enable bits, and sends the AXP803 OFF_CTRL shutdown request. It preserves
unrelated OFF_CTRL bits. It does not tune voltages, CPU clock or shared clock
dividers. Transfer completion is only a request receipt: if execution continues
after the bounded grace interval, it reports a failure instead of claiming
that the phone powered off.

OFF_CTRL `0x32`, shutdown bit 7 and the 500 ms grace interval are supported by
the pinned primary [Linux v6.12 PMIC header](https://github.com/torvalds/linux/blob/v6.12/include/linux/mfd/axp20x.h)
and [poweroff implementation](https://github.com/torvalds/linux/blob/v6.12/drivers/mfd/axp20x.c).
No GPL implementation code is copied into the original policy.

## Candidate and checks

Private profile16 manifest:
`a9ca0fa1a7ae56fb9a6b5dfc6fecab0a6820ddf69061f4fa9289f255dede9470`.
Camera is 31,884 bytes in its 32 KiB slot; input is 27,064 bytes in its 28 KiB
slot. Original kernel JPEG, activation policy, storage boundary and CPU
dispatcher remain unchanged. Apple userland text changes: zero. Timed
watchdogs remain disabled. Camera speed work remains paused.

The normal AHVBOOT transaction verifies 14 old/new files, preserves eight
rollback files, and changes only AES/camera payload, kernel, manifest and input
module. Selector/root/data/M68/N45 are not written during staging. The retained
full 1 GiB rollback is rehashed before staging. The candidate boots by paced
UART `fatload` and complete addressed script RAM SHA verification before
`source`; capture has no automatic expiry and emits a live heartbeat.

`make test` passes **57 CTests and 569 Python tests**, none skipped, and audit
passes. Fault fixtures cover drain failure, absent PMIC, an already-requested
poweroff, backlight failure, failed shutdown transfer, preserved OFF_CTRL bits,
PMIC transient/permanent restoration and MMIO retry ownership. Native modules
cross-link without unresolved symbols and fit their reserved slots.

A fresh frozen 1.1.4 QEMU regression mounts root, passes both AES checks,
attaches the original display client, and reaches clean `MACH Reboot` with its
logical disk hash unchanged. No panic appears. The broad checker is false:
Camera publication and `BOOT_TIME` were unobserved in this window. A changed
source stat is not a content-change claim; the before/after window hashes
match. No new physical 1.1.4 Camera result or QEMU poweroff is claimed.

## Physical acceptance, 5 October 2026

The uninterrupted capture contains two stock `RB_HALT` sequences. Both report
Camera shutdown error zero, completed USB charging-budget restoration, final
halt with IRQs available, authoritative storage drain error zero, and AXP803
OFF_CTRL request `0xc3`. After the selector reboot, both Camera closes report
power restoration success and PMIC/MMIO failure masks zero. No panic or
`cs_invalid_page` appears. The owner observes actual clean poweroff; this
observation supplies the physical result beyond the register request.

The live AHVBOOT profile16 payloads and manifest match their staged hashes.
Full 1 GiB readback is
`629b6f97555ddb68e80fc2b1f78de4c685b570ce884e98cfc6146c14d7595e42`.
Root and data retain the clean bit and both pass fsck exit zero without repair.
All 14 interval checks pass, including protected M68/N45/GPT; all bytes outside
private 7E18 data match the immutable baseline. Recovery writes no device data.
The full original 1 GiB rollback is retained and rehashed.

All six previously extracted images are byte-identical across this trial.
A fourth 1600×1200 JPEG, `IMG_0007.JPG`, independently decodes; its SHA-256 is
`1c308d257d64514a3e6f76c4d5e8584c403aeddd4819ceaf1d004f20d762fec3`.
This does not retroactively supply the missing pre-reboot photo hash from the
earlier persistence test. Capture closed with remote acknowledgement before
Jumpdrive commands. udiskie/gvfs resumed after recovery, with both exports
read-only. [Compact acceptance](../validation/pinephone-iphone313-halt-2026-10-04.json).

AHV-036 follows with stock-family publication/lifetime, real MUSB enumeration,
ordinary pairing, syslog and AFC photo retrieval. Sensors proceed separately.
The owner's short video reports blinking in the paused selector; AHV-046
tracks its unconditional live-framebuffer redraw and independent watchdog
servicing. No selector fix or new USB hardware result is claimed here.
