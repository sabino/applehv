# Secure QEMU kernel entry

This original, QEMU-only wrapper enters the previously reviewed AArch32
bootstrap at physical `0x40200000` after secure EL3 assigns timer PPIs 27
and 30 to GIC Group 1. It links at `0x40080000` and has no Apple bytes.
The AArch32 bootstrap, XNU stage, boot arguments, and device tree remain
separate immutable loader inputs.

Build into a new output directory:

```sh
python platform/baremetal/pinephone-secure-kernel-entry/build.py \
  --out work/secure-kernel-entry-build-001 \
  --a32-image work/native-display-console-001/Image
```

`secure-entry.bin` is loaded at `0x40080000`; `reset.bin` is a 16-byte
synthetic `-bios` reset trampoline; `a32-entry.bin` is an optional, hashed
tail extraction from the reviewed old Image and is loaded at `0x40200000`.
The builder refuses an existing output directory, checks the entry address,
unresolved symbols, and overlap. No source or private input is modified.

The secure machine uses three serial backends: generic virt UART,
secure virt UART, and the PinePhone A64 UART. The wrapper disables inherited
CNTP/CNTV sources and PPIs 27/30 before entering nonsecure AArch32 SVC with
interrupts masked, MMU and caches disabled. The A32 bootstrap supplies
its own stack and kernel boot-argument register.
