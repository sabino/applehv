# 07. Original PinePhone host specification

**Scope update, 23 September 2026:** [ADR-009](adr/009.md) selects a native XNU port as the delivery target. Board identification, firmware handoff, physical driver and recovery requirements below also inform that port. References here to virtual digitizers, guests and hypervisor isolation describe the earlier optional backend; the original kernel/driver plan is [Chapter 21](21-pinephone-native-port.md). The physical port now reaches original N45AP 4A102 interaction; [current status](51-project-status.md) and the [structured host profile](../specs/host/pinephone-a64.json) supersede planning-only implementation claims.

## Hardware scope

The target is the **original Allwinner A64 PinePhone**, not the PinePhone Pro. PINE64 documents Cortex-A53 CPU cores, 2/3 GiB RAM variants, a 720 x 1440 panel, touch hardware, an AXP803 power controller, RTL8723CS wireless and an EG25-G modem. The board-specific device tree and A64 datasheet are starting references for wiring and resources, not substitutes for a reviewed board-revision port. [S12, S13, S16, S17]

Physical ownership and authorized firmware inputs are assumed for experiments. This specification does not imply that the device is a safe everyday phone after installing a research payload. The modem, emergency calling, cameras and physical radio control are excluded from the first bare-metal target.

## Host bring-up order

Begin with existing board-appropriate firmware for DRAM and early clocks. Rewriting DRAM training and power sequencing before validating the guest would add unrelated risk. The reviewed handoff must state CurrentEL, MMU/cache state, memory reservations, device-tree address, usable stack, active CPUs, console configuration and ownership of firmware services.

Use one host core initially. Park additional cores through the existing platform convention rather than letting them execute an uninitialized hypervisor stack. Define a bootstrap allocator and a static reservation map before enabling any guest mapping. The guest never owns BL31 memory, the hypervisor, its page tables, host device buffers or recovery metadata.

The first physical result is a reliable diagnostic console and a controlled halt/reset path. The next is a memory and exception probe. Only then introduce timers, interrupt delivery and a synthetic guest. Apple firmware comes after these steps, not before.

## Required host services

| Service | Minimum experiment requirement | Deferred capability |
| --- | --- | --- |
| Console | Serial diagnostics with bounded output | Interactive debugger |
| Memory | Reserved regions, allocator, checked mappings | Dynamic ballooning or overcommit |
| Interrupt/time | Monotonic timer and reviewed interrupt routing | Multicore scheduling |
| Storage | Read authorized inputs from a removable test medium | Persistent eMMC installation |
| Display | Safe framebuffer/panel output or serial-only mode | GPU acceleration |
| Input | Explicitly initialized touch/controller path | Gestures and sensors |
| Power | Preserve safe firmware policy and monitor failures | Guest-directed suspend/resume |
| Recovery | Known-good boot medium and documented rollback | In-place automatic updater |

No implementation should initialize a peripheral from guessed MMIO constants. The Linux device-tree references must be pinned to a known revision, reconciled with board schematics and checked against the actual phone revision before code is written.

## Display and input are host work

A working Linux display driver cannot be called after Linux has been removed. A bare-metal backend must arrange the real display pipeline, panel reset/power sequence, memory buffers and presentation. Reusing an initialized firmware framebuffer may be an intermediate experiment, but it requires a documented ownership and lifetime contract.

Likewise, touch interrupts, I2C transfers and coordinates must be implemented or supplied through a deliberate firmware service. The guest sees its virtual digitizer; it must not receive the physical PinePhone protocol directly unless the guest driver is intentionally changed and that modification is declared.

## Power, thermal and storage safety

Use removable-media development and a known-good recovery route. Do not include a generic command that overwrites an arbitrary `/dev/sdX` or the phone's eMMC. This release includes no flashing command or production disk image.

Treat PMIC and clock changes as hardware-affecting operations requiring board review. A CPU loop can consume power even when the screen is off; absence of a Linux thermal driver is not absence of thermal constraints. Establish conservative operating settings, watchdog behavior and a supervised test procedure before extended runs.

Guest writes go to an explicitly provisioned work volume. Durable writes require flush ordering, failure handling and a clear mapping to host storage. A guest shutdown should initially stop execution and request host-side cleanup. It should not directly issue PMIC commands.

## Acceptance evidence for a physical port

Record the phone revision, firmware hashes, serial capture, capability values, reserved-memory map, exception tests, recovery test and storage-integrity check. A QEMU-virt probe output belongs in emulator evidence and cannot satisfy this physical acceptance record.

A physical host port is accepted only after it can fail safely: unmapped guest accesses do not corrupt host memory, guest reset preserves recovery capability, interrupted writes cannot affect the original firmware inputs, and a power cycle returns to a documented state. These properties are design requirements, not guarantees provided by version 0.1.0.
