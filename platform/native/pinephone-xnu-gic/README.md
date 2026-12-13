# A64 GIC IOKit provider boundary

This original MIT-licensed slice defines a named AArch32
`IOInterruptController` subclass for a private 4A102 diagnostic. It reads
`GICD_TYPER` through separately injected I/O mapping calls, publishes
under a supplied phandle-derived `IOInterruptControllerXXXXXXXX` OSSymbol,
and supports one interrupt: A64 MMC2 SPI 62, absolute GIC ID 94. It
rejects every other source with unsupported status. The SPI remains masked
until a 4A102 consumer registers and enables it. The dispatch calls the
consumer action and EOIs the full IAR.
No old VIC or EdgeIC consumer is redirected by this code.

The A64 distributor and CPU-interface windows are `0x01c81000` and
`0x01c82000` in the [upstream A64 device tree](https://github.com/torvalds/linux/blob/v6.18/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi).
The [Arm GICv2 architecture specification](https://documentation-service.arm.com/static/5f8ff21df86e16515cdbfafe)
defines distributor `TYPER` at `+0x004`; its low five bits encode the
number of 32-interrupt lines minus one. This first gate requires at least
96 IDs because the A64's MMC2 SPI 62 would be GIC ID 94. It makes no
assumption about other peripheral routing. MMC2 SPI 62 and its level-high
trigger come from that upstream device tree. On a one-CPU GICv2,
ITARGETSR is read-as-zero/write-ignored; on a multicore GIC the adapter
selects CPU 0 and verifies the target field. Group 1 ownership is a
secure handoff prerequisite: the nonsecure provider cannot set IGROUPR
and fails when configuration readback does not match.

The measured private 4A102 base `IOInterruptController` has instance size
`0x5c` and a `0x388`-byte vtable. The source copies its inherited table,
overrides object/metaclass lifecycle, `start`, the inherited vector API,
and one-vector registration and dispatch. All runtime function addresses and inherited
table pointers are injected through `AhvGicProviderBindings`; none are
included here. The producer of `publish_controller` must call the original
`IOPlatformExpert::registerInterruptController` **and verify** the
dictionary contains exactly this object under the supplied symbol without
using the blocking lookup function. The private Apple tree must supply an
actual `AppleARMIODevice` child for the A64 GIC with a unique phandle and
matching name. The service may be published only after that provider is
present and its name checked.

Build an unbound object with:

```sh
python scripts/build_pinephone_xnu_gic.py --out work/new-gic-build
```

The builder records source and object hashes, rejects reused output paths,
and intentionally does not execute XNU or access a device. Host tests cover
the mapping, single-vector setup, masking, and refusal of unsupported
configuration. A [bounded private QEMU run](../../../validation/pinephone-gic-runtime-2026-09-25.json)
has published the named controller in the original 4A102 IOKit runtime. It
used a temporary module placement inside the timer loader's unused slot;
the first attempt at `0x506e0000` collided with the reserved initial
translation tables. A [separate private QEMU diagnostic](../../../validation/pinephone-qemu-gic-spi-2026-09-25.json) then published one MMC2 nub, used the
original 4A102 `IOService::registerInterrupt` path, and drove a real
modeled MMC2 CMD0 completion into GIC ID 94. The source invoked its
consumer, cleared MMC2 status, wrote EOIR with the full IAR, and returned
to kernel execution. The original EdgeIC consumer still faults later;
this does not establish general peripheral delivery or a complete boot.
All binary bindings and IRQ branching remain private. A durable module
reservation must split timer and GIC loads before the initial translation
tables at `0x506e0000`.
