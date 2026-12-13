# 01. Project charter and definition of success

## Objective

Build an inspectable, reproducible route to native iPhone OS on the original PinePhone: a ported XNU kernel and PinePhone drivers running the original legacy userspace. The user clarified this target on 23 September 2026; the binary-adaptation route now reaches interactive N45AP 4A102 userspace on the physical phone, while full platform support remains incomplete. Preserve virtual Apple hardware under local QEMU as the comparison and debugging environment, with exact build identity, logs and modification records. [ADR-009](adr/009.md) records this change from the original virtualization-only target.

Authenticity concerns the origin and behavior of the software. A native kernel port, a virtual Apple machine and replacement frameworks are distinct results; documentation must identify which one is running. The native target requires specific kernel and driver changes while preserving userspace where feasible. It does not promise every original binary will remain unchanged.

## Scope boundaries

The first guest family is S5L8900, starting with an iPod touch profile that avoids telephony dependencies. The first engineering environment is Linux on a development computer. The first execution engine is an existing software emulator, not a newly invented CPU interpreter. The first portable-core milestone is a tested device-model contract, which this release provides only with synthetic devices.

The original PinePhone is the native port target. The previous hypervisor and Android frontend proposals remain optional research, outside the active delivery path. None is implemented in this release. The PinePhone Pro is excluded because it is a different platform, not another spelling of the original phone.

Out of scope for the initial program: current iOS, Secure Enclave replication, production telephony, emergency calling, real Apple account credentials, carrier services, App Store compatibility, secure-boot bypass development, firmware redistribution, performance promises, and cycle-accurate simulation. Excluding an item from the initial program is not a claim that it is fundamentally impossible.

## Required language for claims

A result is one of: **implemented**, **locally tested**, **upstream reported**, **design proposal**, **blocked**, or **not investigated**. Every milestone record includes its class. A mocked executable validates command preparation, not QEMU. A cross-compiled program validates compilation, not exception-level entry. A changed framebuffer validates rendering only if its pixels came from the guest rather than a host-generated splash screen.

A successful firmware experiment records at least: machine profile, source revision, executable hash, guest build and artifact hashes, boot entry, patches and substitutions, console log, host capabilities, storage copy identity, input sequence, and an independently observable guest response. Missing fields reduce the strength of the claim.

## Success criteria by horizon

The active goal is a testable native iPhone OS 1.1.4 port on the original PinePhone. Physical original display/input, offline Photos pinch, Settings brightness and clean reboot are now demonstrated on N45AP 4A102. The near-term target is measured spinlock speed, boot reliability and representative app/keyboard coverage while preserving those accepted behaviors. The same prepared boot bundle should be exercised in QEMU and on the phone, with differences recorded instead of hidden behind a display-only demonstration. [Chapter 15](15-roadmap-and-acceptance.md#track-n-native-xnu-on-the-original-pinephone-active-target) defines the acceptance order.

The first Apple milestone requires a reproducible upstream-baseline boot on Linux. The requested 1.1.4 milestone requires separate evidence; changing a version label is not a port. The native path first needs an exact-kernel feasibility record and then physical diagnostics and original AArch32 supervisor tests. Its [acceptance gates](21-pinephone-native-port.md#development-gates) distinguish kernel output, userspace, interaction and durability. Optional acceleration work retains its separate conformance requirements.

The project must remain useful when an acceleration experiment fails. A faithful software engine, differential tests, and documented peripheral behavior are retained deliverables. Conversely, the existence of software emulation does not justify shipping a false hardware-acceleration claim.

## Ownership and review

Use subsystem ownership rather than broad, unbounded assignments: firmware inventory, emulated storage, interrupt/timer models, display/input, CPU conformance, host firmware, and integration evidence. New hardware constants require a source reference or a clearly labeled hypothesis and test. Review should reject improvements that make a demo look successful while silently changing its meaning.

No schedule or staffing estimate is asserted in this charter. Milestones are based on measurable exits, with explicit dependencies and stop conditions in Chapter 15.
