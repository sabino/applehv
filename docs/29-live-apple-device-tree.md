# 29. The 4A102 live Apple tree and clock handoff

Active issue: AHV-020. Date: 24 September 2026. **A tree extracted from the IPSW is not the tree that iBoot hands to XNU.** This finding changes the next native-port input requirement, but does not boot iPhone OS on the PinePhone QEMU model.

## Measured input difference

The source-tracked [handoff capture](../scripts/capture_ipod_kernel_handoff.py) now stops the working N45AP 4A102 iBoot at the kernel entry and saves both its boot-argument page and the 32,040-byte Apple-format tree at the physical address derived from that page. The capture is read-only with respect to the input firmware and uses the existing mutable NAND work copy. The latest passing private run is `work/native-handoff-010/report.json`; its live tree SHA-256 is `79677294f45ddf2da40fcadf8935fed1df8407a4c38deab17b1e777b515af9eb`. Two earlier live captures had different whole-tree hashes, so the exact bytes are run-specific. Their CPU clock values agreed.

The new bounded [Apple tree reader](../applehv/device_tree.py) inventories nodes and properties without storing firmware bytes in git. It preserves duplicate property names in order, because the observed 4A102 tree contains a repeated `DeviceTree` property. A caller requesting one value gets an error if that name is duplicated. This is the legacy Apple flat-tree format; QEMU also receives a separate PinePhone FDT.

| Source | Nodes | CPU timebase | CPU fixed clock | CPU clock | CPU bus clock |
| --- | ---: | ---: | ---: | ---: | ---: |
| Archived N45AP tree | 73 | 0 | 0 | 0 | 0 |
| Live N45AP tree at iBoot handoff | 73 | 6,000,000 Hz | 24,000,000 Hz | 412,000,000 Hz | 103,000,000 Hz |
| Archived M68AP tree | 77 | 0 | 0 | 0 | 0 |

The archived iPhone tree has not been observed after **iPhone** iBoot preparation. N45AP live values must not be promoted to M68AP facts or copied into a PinePhone clock configuration.

## Effect on the entry diagnostic

The unchanged 4A102 kernel still reaches `_arm_init` and faults at its ARM1176 PPMR read when supplied the live N45AP tree (`work/native-kernel-entry-016/report.json`). The runner now reports the CPU frequencies and whether the supplied tree has a populated timebase. The archived M68AP-tree run (`work/native-kernel-entry-017/report.json`) reports zero clocks and the same earlier PPMR fault. Both are entry diagnostics, not kernel boots.

A separate **private exploratory copy of the staged memory image** changed only that unsupported PPMR read to expose the next dependency. It is not a native A53 replacement: the reset path and memory-attribute behavior still need porting. With the archived M68AP tree, the kernel reached `_machine_startup` and panicked in its clock callback because the declared timebase was zero. With the live N45AP tree, the same bounded experiment reached the clock callback without that panic; a later 2.5-second sample observed changing AArch32 PCs, no recorded exception and no UART output. Private traces and samples are in `work/native-kernel-frontier-004/`, `-006/`, `-007/` and `-013/`. Neither experiment reached a verified kernel console, userspace or a physical PinePhone.

The ARM1176 Peripheral Port Memory Remap Register controls attributes on the original CPU, including when the MMU is disabled. A native A53 path must replace that behavior through valid A53 mappings and a separate reset path; the private read substitution cannot serve as the port. [ARM1176 technical reference manual, section 3.2.49](https://documentation-service.arm.com/static/5e8e358afd977155116a8b47), [Armv8-A short-descriptor memory attributes](https://developer.arm.com/documentation/ddi0487/mc/-Part-G-The-AArch32-System-Level-Architecture/-Chapter-G5-The-AArch32-Virtual-Memory-System-Architecture/-G5-4-The-VMSAv8-32-Short-descriptor-translation-table-format/-G5-4-2-Memory-attributes-in-the-VMSAv8-32-Short-descriptor-Translation-Table-format-descriptors).

## Next acceptance test

Capture an M68AP iBoot-to-kernel handoff, including its prepared tree, or independently construct and validate the **PinePhone** Apple tree with clock values measured from its actual timer source. Replace the PPMR-dependent initialization and reset path with A53-compatible code and demonstrate continued kernel execution without a private instruction substitution. Then observe the first real A64 timer/interrupt or board-driver dependency, with UART output as the next externally visible OS milestone. [Compact evidence](../validation/pinephone-live-tree-2026-09-24.json).

The [A53 timebase diagnostic](30-a53-timebase-boundary.md) subsequently measured a 62.5 MHz architectural counter in the partial PinePhone QEMU machine and confirmed a 64-bit read and timer interrupt path. This is QEMU model evidence; it does not supply the physical phone's frequency or justify copying the live iPod's 6 MHz value into a PinePhone tree.
