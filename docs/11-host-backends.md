# 11. Execution and host backend strategy

The requested delivery route is now a [native PinePhone XNU port](21-pinephone-native-port.md), as recorded by [ADR-009](adr/009.md). The implementation below remains useful reference work; selecting an emulator backend is not completion of the native port.

## Backend matrix

| Route | Purpose | Present implementation |
| --- | --- | --- |
| External QEMU-iOS / Linux / TCG | Establish known guest behavior | Pinned, locally built and executed N45AP reference; modified partial PinePhone model separately tested |
| Portable C synthetic lab | Test contracts without firmware | Implemented and locally executed |
| Linux / KVM / AArch32 guest | Measure acceleration feasibility | Read-only host capability reporter only |
| QEMU virt / AArch64 EL2 probe | Check freestanding build and future experiment entry | Built and executed in QEMU TCG; synthetic CPU/platform evidence |
| Native PinePhone XNU | Requested native OS target | Partial binary adaptation and native drivers; original N45AP 4A102 UI/touch/pinch/brightness and clean reboot physically checked |
| PinePhone bare-metal hypervisor | Optional earlier Linux-free virtual machine | Specification only |
| Android application | Optional earlier packaged software emulator | Specification only |

These routes are not interchangeable binaries. The QEMU-virt probe's execution under TCG is software emulation. It would not demonstrate hardware acceleration on a PinePhone.

## Linux reference backend

The initial backend is a normal, unprivileged process with explicit file access to copied inputs. It supports inspection, debugging and rapid rebuilds. Use the exact upstream revision, record local modifications and retain the compiler/build configuration. Current integration is a command generator, not a library bridge.

The host probe only queries capabilities. It does not create virtual machines, load modules, change permissions or attempt privileged transitions. Missing `/dev/kvm` is reported as absence in that environment, not as a conclusion about another physical host.

## Linux acceleration research

A later KVM experiment must allocate guest RAM, initialize a compatible vCPU, configure exits, inject interrupts and handle state transitions using supported interfaces. It should begin with original supervisor-mode tests and keep MMIO devices synthetic. A KVM test must not silently depend on a patched host kernel without recording that dependency.

The guest hardware model and CPU acceleration are separate. An AArch32 vCPU feature does not instantiate a Samsung device, and a virtual GIC does not match a legacy guest interrupt driver automatically. Conformance evidence is required before integrating a real kernel.

## Bare-metal backend

A bare-metal design can omit Linux while retaining platform firmware. It needs host memory management, exception handling, CPU scheduling policy, interrupt/time services, safe storage, display/input and failure recovery. Host drivers must be reviewed independently of guest device models: one handles actual A64 hardware, the other creates the hardware fiction visible to Apple software.

Before integrating a virtual Apple board, demonstrate a synthetic guest with reserved RAM, an intentional MMIO exit and safe teardown. Do not boot a large proprietary guest simply to discover that the host exception vector or reservation map is wrong.

A software CPU engine on bare metal remains an option. “No Linux” and “hardware accelerated” are independent axes. A negative acceleration experiment should not force an undocumented guest-kernel patch or an abandonment of the software-reference route.

## Android backend

An Android frontend requires an explicit packaging decision: a native CPU/device library, lifecycle adapter, surface, audio/input integration and user-selected local storage. The Linux reference's external-process launcher is not automatically appropriate for Android. Decide whether to embed an engine or adapt an existing Android-capable project after the reference boot and profiling results are available.

AVF investigation is separate from the portable app route. Record supported devices, permitted VM configuration, packaging constraints and permission requirements before promising acceleration. Do not design the only execution path around private permissions that the intended user device may not have.

## Cross-backend invariants

Guest identity, declared modifications, register behavior, time policy and input transformation must remain explicit across backends. Compare normalized evidence at equivalent points. Host timestamps, physical frame scheduling and storage implementation may differ, but the differences must not masquerade as a more faithful guest.

Every backend exposes a stop reason and a capability report. Unsupported paths fail closed with a specific diagnostic. A future `--backend` selector must never fall back silently from hardware assistance to software while continuing to advertise the former.
