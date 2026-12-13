# 04. Hardware-assisted virtualization feasibility

## The question to answer

Can the original PinePhone execute the selected legacy Apple guest with a hardware-assisted CPU path that is observably equivalent to an appropriate software reference over the exercised workload? “The CPU supports ARM” does not answer this. Neither does a successful 32-bit Linux application.

R04 in the research chapter establishes the distinction between AArch32 EL0 applications, AArch32 EL1 guest kernels, and the accelerated host CPU model. The procedure below is a proposed experiment, not a claim that the guest already works.

## Capability gates

**G0: identify the host.** Record board revision, CPU identification, physical RAM, firmware build, kernel configuration when present, and execution environment. The original PinePhone and PinePhone Pro are not interchangeable. A virtual CPU reported by a cloud host is not physical A64 evidence.

**G1: establish EL2 and AArch32 EL1 support.** On Linux, record the KVM API version and `KVM_CAP_ARM_EL1_32BIT` result using the native probe. A non-AArch64 host reports “not tested,” not “unsupported on PinePhone.” On bare metal, record CurrentEL and relevant identification registers before attempting a guest transition. The included QEMU-virt probe only reports these values; it does not create a guest or stage-2 translation tables.

**G2: execute original test code, not Apple firmware.** A future isolated supervisor-mode guest must enter AArch32, modify ordinary register state, use a reserved RAM range, produce a controlled exit and return correctly. The test should deliberately include both successful operations and expected exceptions. A serial message printed by EL2 is insufficient.

**G3: validate architectural semantics.** Build small, separately specified tests for each behavior listed below. Compare register state, exception entry, memory effects and interrupt ordering against a reviewed reference. A successful Linux guest is useful host validation, but does not cover an ARMv6 Apple kernel's exact assumptions.

**G4: validate a complete guest boundary.** Only after G3 passes for the observed workload should a firmware experiment compare boot progress, device traces and guest output. Unsupported operations must fail visibly. A patch or software fallback changes the experiment classification and must be recorded.

## Required conformance inventory

| Area | Questions and measurable outcomes |
| --- | --- |
| ARM/Thumb state | Do branches, exception returns and PC-relative behavior match the expected guest architecture? |
| Privileged modes | Are mode changes, banked registers, SPSRs and interrupt masks represented accurately? |
| System control | Which CP15 accesses occur? What are their documented effects and interception paths? |
| Translation | Which page-table formats, access permissions, domains, alignment and fault status values are used? |
| Address tagging/remapping | Are legacy features such as FCSE actually exercised, and can they be represented correctly? |
| Caches and TLBs | Are instruction visibility and invalidation sequences correct after code or mapping changes? |
| Atomics | Which SWP/exclusive-access behaviors occur, including faults and retry semantics? |
| Floating point | Which VFP state, exceptions and context-switch rules does the guest rely on? |
| Exceptions | Are undefined instructions, aborts, IRQ and FIQ delivered with the expected return state? |
| Security world | Does the selected boot entry rely on secure-world services that a normal guest cannot provide? |

This table is a test agenda. It does not assert that every item is incompatible, used by 4A102, or trap-emulatable on the A53. Register-level implementation must cite reviewed architecture manuals and source evidence, not this table alone.

## Why a hybrid engine is not a free fallback

A hybrid could execute compatible stretches directly and emulate specific operations. The difficulty is maintaining exactly one architectural machine across two execution mechanisms. The engines must agree on hidden CPU state, translation effects, pending exceptions, exclusive monitors, floating-point flags and self-modifying code. A missed semantic difference may execute incorrectly without causing an exit.

Before implementing such an engine, document which instructions or events force a transition, how unsupported operations are identified before execution, how state is exported and imported, and how equivalence is tested. Do not implement a policy that resumes after an unexplained fault merely to make the boot advance.

Software emulation remains the reference. A negative acceleration result is an acceptable research result. It can justify a software-only bare-metal engine or continued Linux-hosted emulation without invalidating the preservation objective.

## MMIO, interrupts and legacy devices

The guest sees an Apple-style device map, not the A64's physical controllers. A stage-2 access fault can participate in MMIO emulation, but access decoding and partial-write semantics still need implementation. The guest's legacy interrupt-controller programming must ultimately result in correct virtual IRQ/FIQ delivery. Giving the guest a modern virtual GIC instead is not transparent to a driver expecting another controller.

Physical interrupts from the host's display, touch or storage hardware are handled by the host backend. They become deterministic guest events only through an explicit translation. Host DMA is an additional isolation concern: guest stage-2 translation does not, by itself, prove that every physical DMA device is constrained.

## Performance acceptance

Measure elapsed cold boot, time to first guest frame, changed frames per second, input-to-visible-response latency, idle CPU/power and worst stall duration. Record whether rendering is software or GPU-backed, whether logging is enabled, and whether the run is cold or restored.

Instruction throughput is diagnostic, not equivalent to visible frame rate. Hardware assistance should be adopted only after measured correctness and end-to-end improvement. No expected speedup or minimum frame rate is claimed in this release.

## Deliverable for the feasibility decision

Produce a machine-readable host report, exact test binaries and source hashes, reference outputs, per-test comparisons, a list of unsupported semantics, and an explicit decision: proceed, proceed with documented guest modifications, retain software execution, or investigate further. None of these decisions may be replaced by a screenshot of an Apple logo.
