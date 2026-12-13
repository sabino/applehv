# 18. First contributor tasks and handoff

The machine-readable queue is `backlog/issues.json`. All issues begin unassigned. Each has an acceptance condition and dependency; the list is a proposed work order rather than a claim that a team is working asynchronously.

## Current handoff

The N45 baseline and physical early handoff are complete within their recorded
scope. Read [current status](51-project-status.md) before picking work. AHV-025
is the active spinlock speed task; boot reliability and representative app/
keyboard coverage are subsequent bounded work. Keep physical, partial-QEMU
and stock N45 reference acceptance separate.

## Original first implementation cycle (historical)

Start with **AHV-001**, a clean Linux build of the pinned QEMU-iOS reference, and **AHV-002**, an authorized baseline-input manifest. Those establish whether the project's nearest existing reference can be reproduced. Keep firmware preparation outside public source history.

Then perform **AHV-003**, a complete baseline run record. A successful result must show guest-origin output and controlled input. A failed result should identify the earliest unexplained stage with source revision, artifact identity and logs. Do not begin speculative 4A102 patches while the reference baseline itself is unverified.

In parallel only where useful, **AHV-005** can gather a read-only capability report from an actual original PinePhone. That does not require guest firmware or a custom boot image and can expose an architecture blocker early. It should not distract from the known software route.

## Rules for AI-assisted contributions

Read `AGENTS.md`, the research corrections and the validation report before writing code. Treat specifications marked unknown as questions, not permission to invent register values. Do not claim execution because a build succeeded. Do not replace a missing firmware result with synthetic output using the same success label.

Prefer one bounded task with a test and evidence record over a large speculative rewrite. For a hardware operation, identify the manual/source section and the intended experiment before implementing it. For an external dependency, inspect its exact source and license before copying code or assuming an API.

Every handoff must report changed files, commands actually executed, test results, inputs used, unresolved blockers and the next smallest experiment. A proposed command belongs under “not run” until its output is captured.

## Suggested subsystem division

The reference-integration owner maintains the source pin and build record. The firmware-inventory owner maintains bounds, schemas and provenance. The CPU-research owner creates original conformance guests and expected outputs. The host-platform owner owns actual board initialization and recovery. The device-model owner owns register behavior, trace comparisons and regression. A reviewer should independently inspect authenticity and safety claims crossing those boundaries.

The first production-quality improvement is not a graphical settings panel. It is a reproducible run that another developer can inspect without guessing which pieces were simulated, patched, copied or merely proposed.
