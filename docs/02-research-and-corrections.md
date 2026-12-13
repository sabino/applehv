# 02. Research findings and corrections

Research date: 17 September 2026. The initial conversation was useful for direction but too confident about boot fidelity and ARM acceleration. This document replaces those assumptions with a bounded evidence base. Source identifiers resolve in `references.md` and `sources/sources.json`.

## Evidence that matters

**R01: A legacy software-emulation baseline exists.** QEMU-iOS has a dedicated first-generation iPod touch implementation. Its author documents a boot of build `3A101a`, reaching a rendered interface with touch input. The documented entry is iBoot, not a complete power-on execution through all earlier ROM stages. The author's preparation guide also describes root-filesystem changes and a directory-backed NAND representation. These are reported results, not AppleHV test results. [S01, S02, S03]

**R02: The exact source baseline is pinned.** The 1G branch was resolved to commit `501c85c4f8a3503965e38d5d4f30a02c4bc9171c`. The board's header and implementation are useful implementation references, not complete manufacturer documentation. The recipe's `-cpu max` is not proof of an exact ARM1176 model, and its memory flag must not be mistaken for the guest RAM allocation performed by the board. [S04, S05, S20]

**R03: Later real userspace is plausible, but workarounds matter.** S5LBox reports 3.1.3 reaching its real home screen. Its detailed README states that it enters the kernel directly, modifies loaded kernel memory, uses storage substitutions and device-tree changes, and defaults to a CPU-rendered path. Keeping source files unchanged on disk does not make the executing system unmodified. Its performance, audio and networking limitations also remain material. This project has not reproduced that result. [S06]

**R04: Hardware capability must be measured.** KVM defines an AArch32-EL1 capability and corresponding vCPU feature. QEMU documents constraints around accelerated CPU models. Supporting 32-bit applications is therefore insufficient evidence for the desired guest OS. These references establish a capability-checking approach, not compatibility of this specific ARMv6 kernel. [S07, S08, S11]

**R05: A Linux-free host is an architectural option.** The original PinePhone's documented platform and the Allwinner U-Boot/TF-A path provide the relevant host-firmware starting point. The proposed EL2 payload still needs its own platform services, rather than inheriting Linux drivers automatically. [S12, S14, S15]

**R06: Android is a separate permission and lifecycle environment.** AVF and its VirtualizationService are platform facilities. Their existence does not establish that an arbitrary APK can run this legacy virtual machine with arbitrary host CPU state and device models. [S18, S19]

## Corrections to earlier project statements

| Earlier shorthand | Replacement engineering statement |
| --- | --- |
| “The old OS should run natively because both CPUs are ARM.” | Instruction-set overlap is one condition. Privileged state, MMU behavior, exceptions and peripherals require evidence. |
| “Trap anything incompatible and continue.” | Some differences may not trap as expected. Each relevant operation needs a verified interception or emulation strategy. |
| “Keep the entire BootROM chain unchanged.” | Full-reset fidelity is a separate gate. The chosen reference enters at iBoot. |
| “S5LBox boots unmodified firmware.” | It executes real Apple code, but its documented running configuration includes modifications and substitutions. |
| “Linux, Android and bare metal are interchangeable backends.” | Shared contracts are desirable; process APIs, permissions, memory ownership and drivers differ substantially. |
| “Four device profiles cover iOS 1 through 7.” | Profiles are research candidates. Each board/build combination needs separate validation. |
| “Once launchd runs, the architectural battle is won.” | It is an important milestone, not proof of graphics, input, storage durability, power or usability. |
| “A public XNU tree makes an early iPhone kernel port straightforward.” | Availability and completeness of the exact device-specific sources have not been established here. |

## Sources not promoted to dependencies

The earlier mention of `rax` as a demonstrated S5L8900 route was not substantiated by the current material inspected for this research pass. It is not part of the dependency plan. Similarly, unspecified “custom firmware” cannot establish that a newer Apple OS has been ported to older hardware. A theme, patched root filesystem, replacement kernel, and genuine new-version port are distinct deliverables.

No boot log, screenshot, or source claim from another project is counted as an AppleHV validation. No online claim establishes safe use of firmware on unrelated hardware or permission to redistribute it.

## Highest-priority unanswered questions

Which exact 4A102 artifacts and preparation changes are required by the pinned N45AP implementation? Which privileged ARMv6 behaviors are exercised by that build? Can those behaviors be reproduced accurately on an A53 through the available virtualization interface without patching the guest? Which guest operations dominate elapsed boot and interactive latency? Which host drivers are unavoidable before a Linux-free display/input demonstration?

These are research tasks with observable outputs. The repository records them as issues rather than burying them in optimistic comments.
