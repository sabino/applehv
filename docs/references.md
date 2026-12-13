# References and evidence boundaries

Research snapshot: 17 September 2026, with native-port references added 23 September. URLs that track a branch or latest documentation can change. QEMU-iOS and the inspected XNU/touchHLE snapshots have recorded commits. A source establishes what its author documents; it does not establish that AppleHV reproduced a result.

## S01: QEMU-iOS repository

https://github.com/devos50/qemu-ios

Primary upstream repository; examined, not built here.

## S02: Martijn de Vos: iPod touch emulation, Part I

https://devos50.github.io/blog/2022/ipod-touch-qemu/

Author report, 2022-10-11. Earliest reference build and boot-entry limitations.

## S03: Martijn de Vos: iPod touch emulation, Part II

https://devos50.github.io/blog/2022/ipod-touch-qemu-pt2/

Author recipe, 2022-12-23. Preparation and writable NAND caveats.

## S04: Pinned QEMU-iOS board definitions

https://github.com/devos50/qemu-ios/blob/501c85c4f8a3503965e38d5d4f30a02c4bc9171c/include/hw/arm/ipod_touch.h

Source-derived addresses; not an independent silicon specification.

## S05: QEMU-iOS 1G branch revision

https://api.github.com/repos/devos50/qemu-ios/branches/ipod_touch_1g

Observed 2026-09-17: 501c85c4f8a3503965e38d5d4f30a02c4bc9171c, committed 2023-11-07.

## S06: S5LBox upstream README

https://github.com/j0shua-SYSON/S5LBox

Author-reported legacy OS 3.1.3 result; mutable upstream, not reproduced here.

## S07: Linux KVM API

https://docs.kernel.org/virt/kvm/api.html

Capability discovery and AArch32 EL1 vCPU requirements.

## S08: QEMU Arm CPU features

https://www.qemu.org/docs/master/system/arm/cpu-features.html

Host CPU limitations under acceleration; current documentation, not a pinned binary.

## S09: QEMU Arm system emulation

https://www.qemu.org/docs/master/system/target-arm.html

CPU and board are independent compatibility requirements.

## S10: QEMU virt machine

https://www.qemu.org/docs/master/system/arm/virt.html

Synthetic board used for a separate capability-probe experiment.

## S11: Linux asymmetric 32-bit support

https://docs.kernel.org/arch/arm64/asymmetric-32bit.html

Distinguish application execution support from guest-kernel support.

## S12: PINE64 PinePhone documentation

https://pine64.org/documentation/PinePhone/_full/

Original A64 PinePhone hardware and recovery documentation; not PinePhone Pro.

## S13: Allwinner A64 datasheet v1.1

https://files.pine64.org/doc/datasheet/pine64/A64_Datasheet_V1.1.pdf

Primary manufacturer datasheet hosted by PINE64. Peripheral overview inspected; not proof of guest compatibility.

## S14: U-Boot Allwinner board documentation

https://docs.u-boot.org/en/latest/board/allwinner/sunxi.html

Host firmware build and boot responsibilities.

## S15: Trusted Firmware-A: Allwinner ARMv8

https://trustedfirmware-a.readthedocs.io/en/latest/plat/allwinner.html

BL31/EL3 runtime and BL33 handoff responsibilities.

## S16: Linux PinePhone device tree

https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64-pinephone.dtsi

Board wiring reference; mutable branch. Pin before implementing a driver.

## S17: Linux Allwinner A64 device tree

https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi

Host resource reference, not an Apple guest map. Pin before use.

## S18: Android Virtualization Framework

https://source.android.com/docs/core/virtualization

Platform architecture; not a promise of permissions for an ordinary APK.

## S19: Android VirtualizationService

https://source.android.com/docs/core/virtualization/virtualization-service

Platform-managed VM lifecycle differs from arbitrary bare-metal EL2 access.

## S20: Pinned QEMU-iOS board implementation

https://github.com/devos50/qemu-ios/blob/501c85c4f8a3503965e38d5d4f30a02c4bc9171c/hw/arm/ipod_touch.c

Review entry PC, guest allocation, helpers and side effects before claiming fidelity.

## Manuals still needed

A reviewed ARM1176JZF-S technical reference manual, the relevant Arm architecture manuals, Cortex-A53 exception-level and legacy execution details, and board-revision schematics must be obtained and cited at register/instruction granularity before implementing an accelerated CPU path. Search results or CPU marketing names are insufficient evidence. These manuals are not claimed to have been completely inspected for this release.

The 23 September follow-up reviewed selected Cortex-A53 and ARM1176JZ-S sections for original software-model tests, as recorded in S24/S25. A complete JZF-S/VFP and architecture compatibility review remains outstanding.


## S21: Apple public XNU 1228 source tree

https://github.com/apple-oss-distributions/xnu/tree/e13b1fa57645afc8a7b2e7d868fe9845c6b08c40

Scoped Apple API inspection found no `osfmk/arm` or `pexpert/arm`; the README still mentions ARM configurations. No `xnu-933` tag matched on 23 September 2026. This is availability evidence, not the exact 4A102 ARM source.

## S22: touchHLE source reference

https://github.com/touchHLE/touchHLE/tree/6d267ab2e8ab54beb0c26440f9a077aebd3fcf7e

App HLE, ARM ABI/loading references and tests. Current stated target is OS 2.x/3.0 apps. CPU execution uses Dynarmic; this supplies neither a native XNU port nor PinePhone drivers. Not built or copied.

## S23: Linux AArch64 legacy instruction compatibility

https://docs.kernel.org/arch/arm64/legacy_instructions.html

Primary implementation documentation for obsolete/deprecated instruction handling, including SWP and CP15 barriers. Does not establish which instructions 4A102 exercises.

## S24: ARM1176JZ-S Technical Reference Manual, DDI 0333H r0p7

[Arm manual](https://documentation-service.arm.com/static/5e8e358afd977155116a8b47)

Section 3.2.49 identifies the shared Peripheral Port Memory Remap register and its CP15 tuple. This JZ-S manual is not a JZF-S VFP specification. PDF hash is recorded in `sources/sources.json`.

## S25: Cortex-A53 Technical Reference Manual, DDI 0500E r0p3

[Arm manual](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519)

Selected execution-state, exception-mode, HCR, AArch32 SCTLR and short-descriptor control sections reviewed for the original QEMU CPU diagnostic. This does not complete the ARMv6 compatibility review. PDF hash is recorded in `sources/sources.json`.

## S26: PINE64 PinePhone v1.2a released schematic

[Schematic PDF](https://files.pine64.org/doc/PinePhone/PinePhone%20v1.2a%20Released%20Schematic.pdf)

The 2020-06-08 v1.2a schematic is identified by PINE64 as the postmarketOS Community Edition revision. Sheets 8 (audio), 11 (LCM/CTP) and 10 (camera) were visually reviewed for board wiring. This is a wiring reference, not local hardware validation.

## S27: PINE64 PinePhone v1.2a revision page

https://pine64.org/documentation/PinePhone/Revisions/PinePhone_v1.2a/

PINE64's revision-specific summary records v1.2a changes and known backlight issues; these describe the revision generally and are not confirmed symptoms of the target handset.

## S28: Linux v6.12 OV5640 sensor driver

[Linux v6.12 OV5640 sensor driver](https://github.com/torvalds/linux/blob/v6.12/drivers/media/i2c/ov5640.c)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S29: libmegapixels PinePhone configuration

[libmegapixels PinePhone configuration](https://gitlab.com/megapixels-org/libmegapixels/-/blob/master/config/pine64,pinephone.conf)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S30: Linux v6.12 AXP803 regulator table

[Linux v6.12 AXP803 regulator table](https://github.com/torvalds/linux/blob/v6.12/drivers/regulator/axp20x-regulator.c)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S31: Linux v6.12 AXP MFD register definitions

[Linux v6.12 AXP MFD register definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/mfd/axp20x.h)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S32: Linux v6.12 A64 CSI clock definition

[Linux v6.12 A64 CSI clock definition](https://github.com/torvalds/linux/blob/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S33: Linux v6.12 A64 pin definitions

[Linux v6.12 A64 pin definitions](https://github.com/torvalds/linux/blob/v6.12/drivers/pinctrl/sunxi/pinctrl-sun50i-a64.c)

Reviewed 2026-10-01 for rear-camera identity Gate 0; external source retained privately, no GPL code copied into MIT implementation.

## S34: Linux v6.12 sun6i_csi.c

[Linux v6.12 sun6i_csi.c](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi.c)

Reviewed for original bounded A64 camera DMA capture. SHA-256 e8c615d3c341c15eea0831bff8db09d7d9b13e2e2a13473f0f95cdacfa350639; external driver code retained privately, not copied into MIT source.

## S35: Linux v6.12 sun6i_csi_reg.h

[Linux v6.12 sun6i_csi_reg.h](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_reg.h)

Reviewed for original bounded A64 camera DMA capture. SHA-256 7f8a00b18f26a566f6fd4d8d7b6b82360aaaeb4802446a14efc49040a5985ffc; external driver code retained privately, not copied into MIT source.

## S36: Linux v6.12 sun6i_csi_bridge.c

[Linux v6.12 sun6i_csi_bridge.c](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_bridge.c)

Reviewed for original bounded A64 camera DMA capture. SHA-256 fd76e8ef48f6cf25e2a648f0ffa8b85dc3771bd8f5e8f0e30eef6baf3e14a592; external driver code retained privately, not copied into MIT source.

## S37: Linux v6.12 sun6i_csi_capture.c

[Linux v6.12 sun6i_csi_capture.c](https://github.com/torvalds/linux/blob/v6.12/drivers/media/platform/sunxi/sun6i-csi/sun6i_csi_capture.c)

Reviewed for original bounded A64 camera DMA capture. SHA-256 e78546cbf78e04d314559d1f6edae86c5e035237e128f2c19f7385bf5ad67708; external driver code retained privately, not copied into MIT source.

## S38: Linux v6.12 sun50i-a64.dtsi

[Linux v6.12 sun50i-a64.dtsi](https://github.com/torvalds/linux/blob/v6.12/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi)

Reviewed for original bounded A64 camera DMA capture. SHA-256 cc9bc2654319a3f7038a6b84961989631afe428828db5fed114f929006721725; external driver code retained privately, not copied into MIT source.

## S39: Linux v6.12 ARM DMA cache range maintenance

[Linux v6.12 ARM DMA cache range maintenance](https://github.com/torvalds/linux/blob/v6.12/arch/arm/mm/cache-v7.S)

Reviewed for noncoherent camera DMA ownership. SHA-256 2a54023e8c37a57f353a776fc7160f6648a8e17e7a800988425bbe62d46214f4; CP15 operation facts only, external GPL source retained privately.

## S40: Linux v6.12 global Allwinner MBUS DMA-offset notifier

[Linux v6.12 global Allwinner MBUS DMA-offset notifier](https://github.com/torvalds/linux/blob/v6.12/drivers/soc/sunxi/sunxi_mbus.c)

A64 CSI is explicitly matched; dma_direct_set_offset maps CPU PHYS_OFFSET to MBUS zero even when CSI is outside the MBUS DT node. SHA-256 6d9b5012288297ebc4364396cac8becf40a3135c8ae037e1857e967269f6b4a8. External GPL source retained privately; address-translation facts only.
