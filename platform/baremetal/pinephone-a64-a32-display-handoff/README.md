# AArch64-to-AArch32 display handoff

Original MIT sources for the one-way, single-core diagnostic described in
[the handoff report](../../../docs/69-pinephone-aarch32-display-handoff.md).

- `monitor.S`: install a minimal EL2 HVC vector while booting NuttX; validate
  the request and descriptor, enter the fixed A32 payload in masked SVC mode.
- `producer.c`: NuttX integration; get the actual initialized framebuffer,
  validate, mask interrupts, copy the payload/record, publish cache writes,
  and invoke HVC. It never returns after handoff.
- `qemu-start.S` / `qemu-link.ld`: CPU/RAM harness for the same monitor. This
  harness has no panel and starts EL1 without an enabled MMU.

The A32 payload is in `../pinephone-a32-display-handoff`. The hardware runner
arms a watchdog before execution. Unexpected monitor exceptions park until
that external recovery. Do not use this as a general-purpose hypervisor.
