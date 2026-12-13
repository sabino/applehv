# Platform implementation boundary

The [shared ARM64 boot probe](../../../docs/26-pinephone-boot-probe.md) builds as a Linux Image-shaped U-Boot handoff candidate and runs on QEMU `virt`. The user confirmed its blue LED entry marker on a physical PinePhone. Its UART output has **not** been captured on hardware. No standalone SD image, physical UART validation or native XNU port is included. The QEMU-virt probe is not a complete PinePhone emulator. The diagnostic was staged on the user's existing JumpDrive FAT partition; the raw bootloader area was left untouched.

The active target is board firmware -> reviewed AArch32 bootstrap -> ported XNU -> original iPhone OS userspace. Follow the N0-N6 gates in `docs/21-pinephone-native-port.md`; the older EL2 design is optional research, not the requested native OS.

See docs/21-pinephone-native-port.md, docs/07-pinephone-host-spec.md and docs/adr/009.md from the repository root.
