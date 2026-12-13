# Platform implementation boundary

Original freestanding AArch64 capability probe. Cross-build with scripts/build_el2_probe.py. It prints CurrentEL and identification registers through the QEMU-virt PL011 and then waits. No guest runs, no stage-2 map is installed and no Apple software is executed. The source is not a PinePhone platform port. This delivery cross-compiled it but did not run QEMU.

See docs/04-virtualization-feasibility.md, docs/07-pinephone-host-spec.md and docs/11-host-backends.md from the repository root.
