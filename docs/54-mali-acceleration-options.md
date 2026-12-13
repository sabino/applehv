# 54. Mali acceleration options

This is an AHV-020 design note, not an implemented driver. The native XNU target remains the selected route; Linux-hosted graphics can help comparison but would not satisfy that target by itself.

## Existing source worth reusing

PINE64 specifies a Mali-400 MP2 in the original PinePhone. Mesa's Lima driver supports Mali-400/450 and primarily targets OpenGL ES 2.0, with OpenGL ES 1.1 also available through Mesa. It does not provide Vulkan. These are upstream capabilities, not results reproduced in AppleHV. [PINE64 device specification](https://pine64.org/devices/pinephone/), [Mesa Lima documentation](https://docs.mesa3d.org/drivers/lima.html).

Mesa also explicitly separates Mali rendering from display control: the GPU writes buffers, while a separate SoC display driver presents them. Its documented Allwinner pairing uses `sun4i-drm`. Consequently a Mali driver cannot replace PinePhone display-engine, DSI, panel and backlight bring-up. [Mesa Lima display documentation](https://docs.mesa3d.org/drivers/lima.html).

## Candidate boundaries

| Approach | Required project work |
| --- | --- |
| Translate supported Apple graphics operations into a renderer with software and Mali backends | Establish the actual submitted operations, buffer lifetime, formats, clipping, blending, synchronization and completion semantics; compare pixels with the reference before acceleration. |
| Replace relevant Apple userspace graphics interfaces with a Mesa-backed implementation | Preserve the old Mach-O/IOKit and surface-sharing contracts, fixed-function behavior and synchronization. OpenGL calls alone do not cover the whole compositor. |
| Drive Mali from native XNU using Lima as a reference | Adapt or implement kernel services for allocation/mapping, GPU MMU, jobs, interrupts, clocks/reset/power and error recovery, and integrate the userspace compiler/renderer. Existing Linux driver code is not directly loadable as an old XNU driver. |

These are alternatives to evaluate, not a chosen ABI or a promise of complete MBX compatibility. The existing PowerVR command stream cannot simply be submitted to Mali. A QEMU host using an accelerated display surface would likewise not prove the guest's rendering operations are accelerated.

## Sequence and decision gate

1. Resolve current driver waits and obtain a stable PinePhone-target UI with a software baseline.
2. Measure actual frame production and rendering cost; distinguish rendering time from CPU emulation, service waits, I/O and input latency.
3. Select a narrow operation boundary and replay the same original synthetic rendering fixtures through software and candidate accelerated backends. Compare pixels and completion ordering, including failures.
4. Integrate real native buffer sharing and panel scanout, then measure physical-phone performance and stability before expanding coverage.

Lima reduces the amount of unknown GPU behavior and is valuable reference source. Adopting acceleration now would expand the current boot/debugging problem; adopting it after a correct graphics contract could reduce CPU rendering work. No expected speedup, Mali execution, native Lima port or complete GPU model is established here.
