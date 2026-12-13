# 06. Guest machine specifications and expansion policy

## Profile status

A profile names an intended guest board, not a guarantee that any listed firmware boots. N45AP 3A101a and 4A102 have bounded local reference results; 4A102 also has a separate physical PinePhone adaptation. [The compatibility matrix](../specs/guest/compatibility-matrix.json) records environment and scope. Other version labels below remain research targets, not a certified maximum-version matrix.

| Profile | Product identity | Planned CPU/SoC family | Initial candidate |
| --- | --- | --- | --- |
| N45AP | iPod1,1 | ARMv6 / S5L8900 | Upstream 3A101a, then 1.1.4 / 4A102 |
| M68AP | iPhone1,1 | ARMv6 / S5L8900 | 1.1.4 and later 3.1.3 research |
| N82AP | iPhone1,2 | ARMv6 / S5L8900 | Later 4.2.1 research |
| N88AP | iPhone2,1 | ARMv7 / S5L8920 | Later 6.1.6 research |
| N90AP | iPhone3,1 | ARMv7 / A4 | Later 7.1.2 research |

The first row is the only implemented launch-plan profile. The M68AP 4A102 archive identity has now been verified, but that row and the other phone rows still require board documentation and independent bring-up before they can become executable profiles. Sharing a CPU family is not enough: peripheral revisions, driver expectations, memory topology, boot formats and graphics paths can differ. See [the iPhone 1G inventory](20-iphone-1g-4a102.md).

## N45AP baseline contract

The baseline targets a single guest CPU, an Apple-style guest physical map, a legacy display/input stack and the upstream NAND representation. Initial command preparation uses the pinned external implementation. It does not instantiate a native AppleHV N45AP model.

The source-derived memory inventory in `specs/guest/n45ap-reference-map.json` records board constants with provenance. Some values are loader placements or emulator helpers rather than physical peripheral addresses. The inventory explicitly identifies these categories. Sizes, reset values, register widths and timing remain null unless verified; null means unknown, not zero.

For every eventually implemented region, require a record containing: base, span, access widths, endianness, reset state, aliasing, side effects, interrupt routes, DMA behavior, clock source, firmware builds observed, source references and tests. A base address alone is not an implementation specification.

## Initial peripheral work packages

**CPU and memory.** Preserve the guest view of RAM, read-only firmware ranges and aliases. Track executable mappings and self-modifying code where the CPU engine requires it. Do not expose host pointers or assume that host and guest physical addresses coincide.

**Interrupts and time.** Model the guest controller's pending, enabled, active and acknowledged states before connecting real timers. Specify edge versus level behavior and ordering of simultaneous events. A periodic timer must define reload, overflow, mask and acknowledgment behavior, not only a counter value.

**Boot storage.** Separate NOR contents, NAND pages/spare data, flash translation behavior and the filesystem. A root filesystem image is not a substitute for every flash-controller operation. Identify precisely which level the reference implementation models and which operations it bypasses.

**Display.** Observe how the guest publishes framebuffer location, format, pitch and buffer changes. An allocated framebuffer address is a placement choice, not necessarily a controller register. A functioning scanout does not imply working GPU commands or every compositing path.

**Touch and board controls.** Model the transport and report protocol the selected guest driver actually consumes. Stable contact identity, release events and report pacing matter. Host pointer input is translated through this model rather than injected directly into an application.

**Power and miscellaneous devices.** Record the minimum power-controller, GPIO and bus responses needed by the observed boot. Explicitly label nonfunctional batteries, sensors or radios. Do not invent realistic-looking values and call them measured hardware behavior.

## Evolving to newer releases

Use an additive compatibility matrix with rows for exact machine/build pairs and columns for boot stages, kernel, userspace, display, input, storage durability, audio, networking and shutdown. Each cell has an evidence reference and a state: unknown, blocked, partial or passed. A successful 3A101a cell must not automatically fill 4A102.

Within one board family, changes may expose previously unused registers, new timeouts, a different flash layout, or stricter driver behavior. Across board families, identify which models can be reused through documented common contracts and which must be new instances or implementations. Avoid branching everywhere on `os_version`; hardware revisions belong in profiles, while firmware-specific workarounds belong in declared experiment policy.

New-version promotion requires an old-version regression run. Retain the earliest functioning build as a reference, because a change that boots one kernel by breaking another may be a workaround rather than a faithful device-model improvement.

## Open specification gaps

The repository does not yet contain a complete S5L8900 register manual, exact flash geometry for every candidate artifact, full GPU command documentation, baseband behavior, or verified device identity for every later profile. These gaps are intentionally visible in the machine-readable inventory. Filling them is part of the research, not a prerequisite silently assumed to be complete.
