# 03. System architecture

## Current delivery architecture

[ADR-009](adr/009.md) selects board firmware, an AArch32 handoff, the adapted
original XNU and native PinePhone modules, followed by original N45AP 4A102
userspace. This route now executes interactively on the physical phone.
QEMU-iOS is the reference/debugging environment; the portable C lab below
remains synthetic and is not its CPU engine. [Current status](51-project-status.md)
records the implemented modules, evidence and open driver/acceptance gates.

The following abstraction describes the original optional emulator design.
It must not be read as the implementation of the native port.

## Separate the reference emulator from the portable experiment

There are two code paths in the initial design. The **reference path** uses an externally built, pinned QEMU-iOS process to establish guest behavior. The **portable path** is AppleHV's future hardware-model abstraction, currently represented only by a small C17 synthetic lab. They share design requirements, not an implemented execution engine. No adapter currently runs QEMU's CPU against `core/bus.c`.

This distinction prevents a repository with several appealing folder names from being mistaken for an integrated emulator. The reference path is selected because recreating a CPU and flash stack before observing one real boot would add avoidable uncertainty.

```text
Evidence and orchestration plane (Python, Linux first)
  inventory -> manifest -> verify -> isolated run directory
            -> external emulator command -> captured evidence

Future execution plane
  CPU engine <-> guest address-space adapter <-> device models
      |                   |                        |
  exceptions          RAM / ROM              IRQ / DMA / time
      |                   |                        |
  -------------------- host contracts ----------------------
  storage files | display surface | input | monotonic time
```

The evidence plane must not need access to guest secrets or hardware privilege. It produces a proposed run but does not silently start it. The execution plane should be usable without Python once a bare-metal implementation exists; Python is a build and lab tool, not a guest runtime dependency.

## Module contracts

**Machine description** binds a board identity, guest memory regions, device instances, interrupt routes, boot-entry policy, and allowed artifact roles. It must distinguish sourced fields from hypotheses. Guest RAM size, host RAM size, and an emulator command-line memory flag are separate facts.

**CPU engine** owns architectural execution state. Its exit interface eventually needs an explicit reason such as MMIO, interrupt window, shutdown, fatal exception, budget exhaustion, or unsupported instruction. A proposed state-transfer format includes general registers, banked state, CPSR/SPSRs, floating-point state, CP15 state and pending exceptions. The initial release does not implement this format or a CPU.

**Address-space layer** handles guest physical transactions, not arbitrary host pointers. Devices receive an offset and access width. A future DMA transaction re-enters the same validated guest-memory interface; it cannot dereference a guest-provided host address.

**Device models** own reset state and externally observable behavior. Register access, asynchronous completion, interrupt changes and reset must be testable independently. A device must not consult wall-clock time directly or write to arbitrary host paths.

**Host backend** owns real storage, presentation, input capture, threads, memory allocation and termination. A Linux process backend may use OS services. A bare-metal backend must implement or deliberately exclude them. Neither backend may let the guest control host power rails or flash storage without an explicit, reviewed mapping.

## Determinism and run state

Synthetic tests use a monotonic integer guest clock and fixed-order event queue. Real engines may later derive guest time from executed work or from host time. That choice belongs in the run manifest; it must not vary implicitly between two comparison runs.

The current core is single-threaded and has bounded storage. This is deliberate: interleaved CPU and host-device threads complicate ordering before the basic hardware behavior is known. A future renderer can consume immutable framebuffer copies without becoming a source of guest timing decisions.

A complete snapshot needs CPU state, RAM, each device's state, pending events, interrupt levels, storage generation and backend configuration. Copying RAM alone is not a snapshot. Restoration across versions requires explicit compatibility rules and checksums; it is not part of version 0.1.0.

## Errors and unsupported behavior

A guest-visible unmapped access is different from a host programming error. The current synthetic bus returns explicit statuses. Future engines must translate appropriate guest failures into architectural exceptions and reserve process termination for unsupported or unsafe host conditions. Returning zero for every unknown register is prohibited because it turns missing hardware knowledge into misleading forward progress.

Exploratory stubs can be useful, but each must be named in the run's substitution record, have a bounded value/behavior policy, and make a boot result ineligible for strict hardware-fidelity claims. A diagnostic counter alone is insufficient when the stub changes guest behavior.

## Reuse and licensing

Only original scaffold code is included. Incorporating upstream QEMU devices later requires preserving their license and notices, reviewing how their APIs depend on QEMU, and deciding whether adaptation is worthwhile. A portable C core is a direction, not a claim that a GPL emulator can be relicensed by moving its source into a new folder.

The first reuse strategy is process-level orchestration. A later shared device library requires a concrete adapter, differential tests and an explicit distribution review. See ADR-003 and ADR-007.
