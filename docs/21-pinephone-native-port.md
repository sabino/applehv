# 21. Native XNU on PinePhone: feasibility and first image

Date: 23 September 2026. **Historical design proposal and static analysis.**

Later work now runs interactive N45AP 4A102 userspace on the physical phone.
Statements below about the untouched postmarketOS install and absent physical
execution describe this original planning pass. See [current status](51-project-status.md)
and [current roadmap](15-roadmap-and-acceptance.md) for accepted and open gates.

## Requested result

The user wants iPhone OS to be the phone's operating system. The target is:

```text
A64 Boot ROM
  -> board SPL (DRAM and early platform setup)
  -> TF-A BL31 + U-Boot
  -> reviewed bootstrap into AArch32 EL1
  -> ported XNU with A64/PinePhone drivers
  -> original iPhone OS 1.1.4 userspace
```

There is no Linux host in this target. The earlier EL2 virtual Apple machine is a different architecture, retained as optional research. QEMU remains the local debugging reference. See [ADR-009](adr/009.md).

The reported phone is a postmarketOS Community Edition, possibly 32 GB, currently running postmarketOS. Physical revision, RAM, boot medium and firmware versions have not been read from the device. The installed device tree will identify the running configuration; it does not independently prove the PCB revision. No phone has been accessed or flashed in this investigation.

## Assessment of the proposed native boot chain

**Plausible direction, with substantial unresolved work.** Recreating Apple's BootROM, LLB and iBoot is unnecessary for a direct port: our bootstrap needs to provide the kernel's actual entry contract. Renaming the machine or constructing an Apple-style device tree alone cannot supply missing drivers.

1. **Keep established board firmware.** U-Boot's Allwinner flow already supplies SPL, BL31 and U-Boot proper in `u-boot-sunxi-with-spl.bin`. A64 requires BL31; SCP/Crust is optional in that build flow. Begin with a reviewed PinePhone configuration, including its existing power-firmware choices, instead of rewriting DRAM or PMIC initialization. [S14, S15]
2. **Establish a usable kernel implementation.** The extracted 4A102 kernel's own version string identifies `xnu-933.0.0.211.obj~2/RELEASE_ARM_S5L8900XRB`. Apple's public repository returned no `xnu-933` tag. The nearby `xnu-1228` source at `e13b1fa57645afc8a7b2e7d868fe9845c6b08c40` has i386/PowerPC machine directories but no `osfmk/arm` or `pexpert/arm`, although its README mentions ARM build configurations. This scoped check does not prove that every possible source archive is incomplete; it does show that a ready-to-build exact ARM tree is not established. [S21]
3. **Test CPU compatibility.** A53's AArch32 execution support does not reproduce every ARMv6 behavior. Review privileged CP15/MMU/cache/exception assumptions and legacy instructions used in userspace. For example, Linux's AArch64 compatibility documentation explicitly needs handling for obsolete SWP and deprecated CP15 barriers. Whether and where 4A102 exercises each behavior needs evidence. Instruction compatibility fixes inside a native kernel do not require replacing the whole OS with a virtual machine. [S23]
4. **Preserve software interfaces above the drivers.** Native display, touch and storage drivers must provide the kernel and user-client interfaces expected by the original frameworks. A framebuffer pointer alone is not evidence that SpringBoard can render. Keeping UIKit, graphics libraries, daemons and every application unchanged is a goal, not an established outcome. These dependencies must be traced against this exact build.
5. **Use meaningful milestones.** A kernel banner is early progress. A successful `launchd` execution additionally needs working address spaces, exceptions, executable loading and system-call behavior. Graphics, input, writable state and power management remain substantial work afterwards. Neither an Apple logo nor `launchd` establishes a usable phone.

The Hackintosh/OpeniBoot analogies help explain the direction, but do not supply this port's implementation. QEMU's legacy device model demonstrates software emulation of another board; it does not establish A53 privileged compatibility or an A64-native XNU port.

## First static kernel evidence

The unmodified decompressed kernel is the artifact hashed in [Chapter 20](20-iphone-1g-4a102.md). `inspect-macho` accepted its 32-bit little-endian ARMv6 Mach-O and bounded its segments. Ghidra found these imported symbols:

| Symbol | Virtual address | Use in the next investigation |
| --- | --- | --- |
| `_arm_init` | `0xc01a27bc` | Imported label; reconstruct entry path and initial mappings |
| `_pmap_bootstrap` | `0xc0058880` | Trace memory and page-table assumptions |
| `_PE_init_platform` | `0xc0160418` | Boot arguments, device-tree setup and staged platform initialization |
| `_pe_identify_machine` | `0xc015fd84` | Boot-argument validation and platform/clock discovery |
| `_PE_init_iokit` | `0xc0160314` | IOKit startup and required boot properties |

Decompilation of the three platform functions succeeded. It shows device-tree initialization and a later interrupt-initialization path. Machine identification checks a 16-bit field at boot-arguments offset 2 against 4; this is a different check from iBoot's SYSIC epoch 3. Treat field names/layout and inferred control flow as provisional until checked against instructions and a captured kernel handoff. These virtual addresses are not a physical load/entry recipe. No kernel instruction was modified or executed in this pass.

Private evidence: `work/pinephone-planning-001/xnu-source-audit.json` and `ghidra-validation-002.json`. Decompiled Apple code remains outside git.

The follow-up [kernel-entry investigation](22-kernel-entry-contract.md) resolves the declared entry and first MMU/CPU initialization path, with a tested read-only thread-state decoder. The kernel still has not executed locally.

The next [original CPU diagnostic](23-aarch32-cpu-tests.md) now boots in QEMU's A53 model and exercises AArch32 entry, exceptions and a basic mapping. Static tracing identifies additional memory reservations and a concrete Samsung timer/interrupt replacement boundary. These results advance N0; they do not fulfill the physical N1/N2 gates.

The [shared ARM64 boot probe](26-pinephone-boot-probe.md) adds a Linux Image-shaped entry, FDT board detection and a firmware-initialized UART path. It executed on QEMU `virt` and recognized that board. A copy was staged in the user's existing JumpDrive FAT partition using its original boot script and DTB; the user confirmed its PinePhone blue LED entry marker on physical hardware. That proves the U-Boot handoff and original GPIO write path reached the marker, while physical UART output, CPU register values and on-screen output remain unverified. No standalone SD image has been created. The follow-up [local QEMU PinePhone platform contract](27-pinephone-qemu-platform.md) is a separate, incomplete virtual machine development slice.

## Minimum removable diagnostic image

The first bootable artifact should contain original diagnostic code and board firmware, with serial output before Apple code is introduced. Its purpose is to establish a reliable hardware entry and recovery path.

| Component | Required before building/testing |
| --- | --- |
| Board identity | Actual PinePhone revision, RAM, current firmware and boot medium |
| Firmware bundle | Pinned PinePhone SPL/U-Boot/TF-A sources and configuration, hashes, licensed inputs; record SCP firmware choice |
| Diagnostic payload | Original AArch64 entry, console, CPU/CurrentEL report, checked RAM reservations, bounded failure/stop path |
| Handoff | Explicit load/entry addresses, DTB pointer, EL/security state, cache/MMU state, stacks, active cores, interrupt masks and firmware services |
| AArch32 test | Separate original supervisor payload covering entry, exception vectors, memory translation, timer/IRQ and required instruction semantics |
| Recovery | Verified serial access, known-good removable medium and return to existing installation |

U-Boot `bootelf` is one possible loader, but it has its own calling convention and configuration requirements. Its existence does not establish the clean CPU state or XNU boot ABI we need. Select and test the actual handoff before assigning addresses. [U-Boot bootelf documentation](https://docs.u-boot.org/en/latest/usage/cmd/bootelf.html)

Proposed regular-file image layout, pending firmware size and board review:

```text
sector 0          MBR
offset 8 KiB      board boot bundle; must end before first partition
offset 8 MiB      FAT boot partition: diagnostic payload, board DTB,
                  explicit SD boot configuration and hash manifest
later             separately provisioned test data / local OS volumes
```

The 8 MiB boundary is our proposed padding, not a hardware requirement. The Allwinner ROM's traditional 8 KiB location is documented and fits MBR; it overlaps GPT metadata. A64 also supports the documented 128 KiB alternative for a separately reviewed GPT layout. An eventual builder must check bounds and overlaps and create a new regular file; it must not select or write a block device implicitly. [S14]

PINE64 documents microSD firmware boot priority over internal eMMC. The SD boot configuration must select the intended payload explicitly: ROM firmware priority alone does not constrain U-Boot's later OS search. First tests should preserve the installed eMMC and its boot partitions. Power down and remove the test card for the reviewed return to the existing boot path. This reduces recovery risk; it is not a guarantee against hardware damage or unintended writes. [PINE64 boot priority](https://pine64.org/documentation/PinePhone/Installation/Boot_priority/)

Using existing postmarketOS for read-only board/storage identification is a diagnostic step. It is not part of the final native boot chain. No installation, SD image generation or flashing was performed for this plan.

## Development gates

| Gate | Acceptance evidence |
| --- | --- |
| N0: kernel feasibility | Exact source availability record; traced entry/boot-argument/MMU/CPU dependencies; proposed binary adaptation or source reconstruction with known gaps |
| N1: PinePhone diagnostics | Reviewed SD firmware and handoff; physical serial capture, reservation map and recovery test |
| N2: native CPU/platform foundation | Original AArch32 supervisor tests pass on the phone, including exceptions, mappings, timer/IRQ and selected legacy behavior |
| N3: native kernel progress | Declared kernel changes reach repeatable XNU diagnostics with real A64 memory/interrupt/timer support |
| N4: first userspace | Original executable loading, dyld/syscalls/Mach behavior and a minimal filesystem; then repeatable `launchd` from identified 4A102 inputs |
| N5: interactive system | Required graphics/user-client and input interfaces; genuine SpringBoard frames and controlled touch/keyboard response |
| N6: durable state | Writable test volume, flush/reopen and interrupted-write checks; changed Settings and Contacts survive a full shutdown/boot |

A RAM-backed initial filesystem can postpone an SD/eMMC data driver; durable storage cannot. Use removable test storage before internal installation. Audio, Wi-Fi, suspend/thermal policy and the Quectel modem each require later explicit driver/service work. Nothing here promises Apple's telephony services can use that modem unchanged.

N0 and the existing QEMU reference are the useful local work now. N1/N2 need the actual device and a reviewed test procedure. There is no evidence-based date for an interactive native boot yet. The initial diagnostic image and the finished iPhone OS image are separate deliverables.

## Where touchHLE helps

Reviewed `touchHLE/touchHLE` at `6d267ab2e8ab54beb0c26440f9a077aebd3fcf7e`. It is an app-level compatibility implementation: it replaces OS frameworks and executes application code with Dynarmic. Its stated current target is iPhone OS 2.x/3.0 apps, with a focus on games. This is adjacent research, not evidence of 1.1.4 system compatibility. [S22]

| Reference | Useful to this native effort | Boundary |
| --- | --- | --- |
| `src/abi.rs` | ARMv6 calling conventions, Thumb function pointers, argument/return marshalling, links to Apple/Arm ABI documentation | Verify each rule against 4A102 before adopting it |
| `src/mach_o.rs`, `src/dyld.rs` | App loading, linking and symbol-resolution concepts for inspecting userspace dependencies | HLE-generated SVC identifiers are internal dispatch, not XNU system-call numbers |
| `src/libc/mach/`, framework implementations | Inventory of interfaces apps use; hypotheses for targeted tests | `mach_msg` is currently a success-returning stub, not real cross-process IPC; this cannot satisfy the original OS services |
| `tests/README.md`, `tests/TestApp_source/` | Small behavioral tests and comparison methodology | Requires version-appropriate tools; upstream reports only partial execution of its tests on an iOS 5.1.1 device, not a 1.1.4 reference |
| `src/cpu.rs` | ARM execution/debugging reference | Dynamic recompilation does not demonstrate native A53 execution of XNU |

Use touchHLE to inform ABI investigation and original test design, especially after the kernel reaches userspace. It supplies neither the PinePhone boot chain nor the privileged ARM kernel port, physical drivers or a ready replacement for the original keyboard. No touchHLE code was copied or built; any later reuse must preserve its MPL-2.0 and component license obligations. [S22]
