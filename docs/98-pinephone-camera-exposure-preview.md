# 98. Rear-camera exposure and diagnostic preview

1 October 2026, AHV-030 checkpoint. The physical OV5640 now delivers settled
indoor exposure and an upright, recognizable 180 × 240 diagnostic preview.
The accepted single-core build presents 159 frames at **5.545 fps**. It does
not yet connect to the stock Camera app or LKImageQueue, and it does not meet
the 15 fps target. [Compact evidence](../validation/pinephone-camera-preview-2026-10-01.json).

## Capture and exposure

The sensor stays streaming while AEC/AGC settles. The receiver pauses between
accepted captures so the CPU owns each complete 640 × 480 UYVY frame during
statistics and conversion. Each rearm discards its first frame-done event.
This is consecutive accepted sampling, not capture of every sensor frame.
Every capture checks DMA ownership, poison guards and changed rows; full
luma/CRC/exposure diagnostics run periodically in preview mode. Sample count,
elapsed time and poll iterations are bounded.

Physical run 1 starts with mean luma 4.104 and reaches 120.545 at 0.770 seconds.
Its 63 warmed samples remain within 120.545–121.371. In run 4 the owner covers
the rear lens before boot and uncovers it on cue. Covered samples 1–39 have
mean luma 3.559–4.539; moving-scene samples 40–59 rise through
39.595–118.803. Both runs restore hardware and cleanly reboot. Flat darkness
is logged as darkness; untouched poison rows remain a transfer failure.

The accepted final run 8 samples 160 frames. Its final image has mean luma
119.869, range 6–255, shutter 972 lines, gain 144/16 and automatic exposure
flags zero. The scene moves during this run, so it is not a static-scene
stability measurement. Register and timing facts come from the pinned sources
in [the capture chapter](96-pinephone-camera-capture.md) and sources S41/S42.
The original counter reader rejects A64 rollover boundary values and
backward readings, with bounded retries; this run records 903,613 rejected
reads and no retry exhaustion. Poll loops retain independent iteration bounds.

## Orientation, conversion and display

Masked sensor updates preserve binning while setting both flip bits and
clearing both mirror bits. Readback verifies `0x3820=0x47` and `0x3821=0x01`
before streaming. The remaining 270° clockwise turn, nearest-neighbour
reduction and full-range BT.601 UYVY-to-BGRA conversion happen together on
XNU's existing core. No full-size intermediate BGRA frame is needed.

Capture stays in reserved `0x59000000..0x59100000`. Preview and backup storage
occupy `0x59100000..0x59300000`, with guarded extents and Device mappings.
The preview occupies `(270,1200,180,240)` on the 720 × 1440 panel, below the
guest image. It does not write the guest framebuffer. The panel rectangle is
saved before first presentation and restored byte for byte. Guest CRC remains
`a78c04ad`; full scanout CRC returns to `0fc06db7`.

The first-to-last presentation interval is 683,896,737 ticks at 24 MHz.
There are 158 gaps between 159 frames:
`158 * 24000000 / 683896737 = 5.545 fps`. This measures the diagnostic path
including capture/diagnostic overhead, not the larger app destination.
Repeated CRC-framed UART chunks reconstruct the final 90 × 120 RGB thumbnail
with every chunk present, no invalid chunk and no invented pixels. The known
upright box and R2-D2 scene establishes orientation.

The exact stock interface was corrected after further Ghidra inspection:
400 × 304 is the crop request; its six destination surfaces and LKImageQueue
are **304 × 400 BGRA**, stride 1,216, allocation 486,400 bytes. The inspected
live-preview setup adds no second quarter-turn.
[Interface map](95-m68ap-camera-interface-map.md).

## Executed checks and retained limits

The delivered sources pass 39 CTests and 465 Python tests, including an
independent floating-point color reference, both quarter-turns, guarded
strides/extents, overlap rejection, panel save/restore, counter rollover,
stream failure cleanup and orientation readback rejection. Cross-builds cover
capture, preview and thumbnail configurations. The repository audit passes.

The exact run-8 QEMU gate reaches bounded unavailable-camera reporting and
clean reboot with its 1 GiB logical image unchanged. It models neither sensor
nor CSI and proves no physical frame behavior. Physical run 8 passes sensor
standby, idle CSI, restored clock/pads/power, frame/preview guards and panel
restoration, then clean BSD/Mach reboot and Jumpdrive recovery. All eight
complete storage-region hashes match before/after the read-only boot; both
HFS data clean bits remain set. No data restore or fresh fsck was performed:
the data is byte-identical to the previously fsck-checked baseline.

A later experimental CPU1 lifecycle boot stalls and watchdog-reboots without
a result. It is failed evidence, with unchanged protected storage. The owner
then selects single-core work. The offload code is removed from the active
build, the accepted run-8/profile7 files are restored and fully verified, and
the phone is left in read-only Jumpdrive recovery. That restoration is not a
new boot. N45 remains the default; the M68 HOME rollback remains available.
[Decision and failed experiment](99-pinephone-camera-offload-feasibility.md).

The next acceptance is delivery through the stock Camera app's real
CoreSurface requests, async completion and LKImageQueue lifecycle, with
upright settled imagery and a measured delivered rate. Continuous DMA
ownership, sustained app responsiveness, 15 fps and still-photo saving remain
open. Private sensor tables, Apple images, raw decompilations, full UART logs
and recovered photographs remain outside git.

The subsequent [app bridge checkpoint](100-pinephone-camera-app-bridge.md)
adds service registration, disposable RAM data writes and host-tested
continuous-buffer ownership. It does not replace the physical result above.
