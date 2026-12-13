# 99. Camera execution decision

1 October 2026. AHV-030 remains in progress. **The current implementation
route is single-core**, following the owner's request after the second-core
phone trial stalled. Keep the measured sensor-register orientation and
exposure setup, and connect the working capture/conversion path to the stock
Camera app. The remaining transpose and BGRA conversion may run on XNU's
core. Measure the delivered rate; 15 fps remains a target, not a result.

The comparison below was reported before either offload route was built.
Neither DE2 conversion nor second-core pixel conversion has run physically.

| Route | Established source facts | Required work and uncertainty |
| --- | --- | --- |
| A64 DE2 video plane | Mainline A64 mixer 0 has one video channel and three UI channels. Its video-plane path accepts packed UYVY, scales YUV and applies a selectable color matrix. | Moderate work for an overlay: reserve a channel, program full-range BT.601 explicitly, synchronize DMA ownership and restore every changed mixer register. The reviewed video-plane path offers no quarter-turn property. It feeds the display blender; producing the Camera app's BGRA memory surfaces additionally needs a separately investigated writeback path. |
| Second Cortex-A53 core | The phone reports TF-A `v2.2-904-gf9ea3a629`; that exact source revision implements PSCI CPU_ON and CPU_OFF for the Allwinner platform. CPU_ON selects nonsecure AArch64 EL2 when the caller's secure configuration permits EL2. | Larger initial implementation, but a direct fit for memory output: bounded startup/stop, isolated stack and exception vectors, verified shareable memory attributes, noncoherent CSI ownership, a frame ring and conversion/transpose into BGRA. Physical startup, coherence, shutdown and throughput still need measurement. |

The initial decision chose the second core for memory output and left DE2
as a later display optimization. That route is now deferred. The current
diagnostic pauses CSI for each CPU callback and
discards a startup frame on every rearm. That capture schedule must change
to a continuous, explicitly owned DMA ring to support the target.

Any future second-core agent must operate outside XNU, share only reserved frame buffers and a
small versioned mailbox, and never receive guest process or kernel state.
Start with a CPU_ON/ready/stop/CPU_OFF lifecycle gate. Then test producer and
consumer ownership, cache attributes and failure shutdown before enabling
CSI on that core. XNU's core may submit requests and deliver completion;
conversion, scaling and any remaining quarter-turn belong to the agent.
Do not introduce cacheable/Device aliases to the same physical memory.

Sensor flip and mirror use both OV5640 sensor/ISP bits (`0x06`) in registers
`0x3820` and `0x3821`, preserving binning and unrelated bits. Mainline's
control polarity also depends on its mounting property; no such property
was found in this phone's inspected camera node. Physical exported frames,
compared with the known upright box/R2-D2 scene, decide orientation here.
The diagnostic requires a quarter-turn; the stock interface requires a
304 × 400 portrait destination for a 400 × 304 crop request, as corrected
in [the exact-build interface map](95-m68ap-camera-interface-map.md).

Each physical gate retains the reviewed reserved-memory boundaries,
restores sensor/CSI/panel state, reboots cleanly, and compares all eight full
storage hashes. Boot-file preparation occurs before that read-only interval,
with checked rollback copies and the N45 default preserved. Host math tests
and an exact QEMU boot gate precede each phone trial. QEMU's lack of physical
CSI and cache timing must remain explicit in the results.

Primary references are the pinned Linux v6.12
[mixer](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/sun4i/sun8i_mixer.c),
[video plane](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/sun4i/sun8i_vi_layer.c),
[scaler](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/sun4i/sun8i_vi_scaler.c),
[color conversion](https://github.com/torvalds/linux/blob/v6.12/drivers/gpu/drm/sun4i/sun8i_csc.c),
and [OV5640 driver](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/ov5640.c),
plus TF-A revision `f9ea3a6291b45bddda0564e8ff654a615933b173`
[platform power operations](https://github.com/ARM-software/arm-trusted-firmware/blob/f9ea3a6291b45bddda0564e8ff654a615933b173/plat/allwinner/common/sunxi_pm.c)
and [PSCI context setup](https://github.com/ARM-software/arm-trusted-firmware/blob/f9ea3a6291b45bddda0564e8ff654a615933b173/lib/psci/psci_common.c).
Private copies, their hashes and exact-build Ghidra observations are retained
under `work/camera-viewfinder-20261001-001/`; external code and Apple
decompilations are not copied into the original implementation.

## Deferred offload experiment

The experimental lifecycle agent used a fixed reserved entry at `0x59400000`,
an EL2 call handler at `0x59408000`, and a versioned mailbox at `0x59410000`.
It confirms core 1 is off before initializing the mailbox, checks a
synthetic payload CRC and core/EL identity, then requests STOP and requires
PSCI to report OFF before releasing ownership. This first gate uses
uncached memory and touches neither sensor, CSI nor panel. Cacheable frame
sharing and pixel conversion were not implemented.

Initial QEMU attempts exposed two pre-existing harness limitations: a
secure `-bios` suppressed internal PSCI and started both CPUs, and the
secure wrapper never installed its resident EL2 vector table. The revised
harness starts CPU 0 through the generic loader, checks CPU power/conduit
properties before execution, and installs the vector table in the original
wrapper. Failed attempts remain failed evidence; their initial
`psci_emulated` label was an assumption and is superseded by these property
checks. No QEMU source revision or device model was replaced.

The returning trampoline used A32 caller-saved register r3. It must not
use A64 x16 as a scratch register because that aliases an A32 banked
register. Only the original initializer's reviewed handler prefix changes;
private Apple images and every guest volume remain unchanged.

QEMU run 13 executed CPU_ON, checked the payload and core/EL identity,
completed STOP/CPU_OFF, and reached `MACH Reboot` with the read-only image
unchanged. The UART polling loop missed the final reboot line when PSCI
terminated QEMU; a separate receipt verifies that line in the final log.

Physical run 9 booted XNU, produced no core-test result, and returned through
the watchdog after stalling. It did **not** complete a clean reboot and does
not prove CPU_ON or any offload capability on the phone. The precise stall
site remains unknown. At the owner's request, the original experimental
sources, candidate profiles and failed-run logs are retained privately under
`work/camera-viewfinder-20261001-001/`; the offload code and its bootstrap
changes have been removed from the active build. Subsequent camera work uses
the previously accepted single-core path.

Full post-run hashes confirm all eight protected regions unchanged and both
data clean bits set. The accepted single-core profile7 was restored with full
live-file readback, the added agent removed, and all seven non-boot protected
regions rechecked. N45's default and the HOME rollback are preserved. This
restoration did not boot the phone; it remains in read-only Jumpdrive recovery.
