# 28. Measured 4A102 kernel handoff and PinePhone QEMU entry

Active issue: AHV-020. Date: 24 September 2026. **The original 4A102 ARMv6 kernel executes its entry and reaches `_arm_init` in the partial PinePhone QEMU machine. It does not boot iPhone OS there.** No Apple binary or firmware-derived patch is tracked in git.

## Capture the reference state

The working N45AP/iPod touch 1G reference boots the same 4A102 kernel Mach-O found in the M68AP/iPhone 1G archive (SHA-256 `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f`). A GDB hardware breakpoint at physical `0x080607ec` stops iBoot immediately before the kernel's first instruction. The source-tracked capture command reuses an **already mutable NAND work copy**; QEMU might update that directory. NOR uses a temporary snapshot. Choose a new evidence directory each time:

```sh
python3 scripts/capture_ipod_kernel_handoff.py \
  vendor/qemu-ios/build-applehv/qemu-system-arm \
  --bootrom work/ipod-4a102-run-055/bootrom.bin \
  --iboot work/ipod-4a102-run-055/iboot.bin \
  --nand work/ipod-4a102-run-055/nand \
  --nor work/ipod-4a102-run-055/nor.bin \
  --out work/native-handoff-next
```

The observed `work/native-handoff-007` capture stopped with `PC=0x080607ec`, `CPSR=0x1d3`, and `r0=0x0866c000`. GDB then used `monitor quit` to end QEMU without resuming the kernel. It recorded `TTBR0=0x180fc000`, `TTBR1=0`, `TTBCR=0`, `SCTLR=0x00c50878`, and `DACR=3`. The first five words of the 4 KiB boot-argument page were `0x00040001`, virtual base `0xc0000000`, physical base `0x08000000`, memory span `0x07400000`, and initial table address `0x08670000`. A pointer at offset `0x30` was `0xc0664000`, and the next word was `0x7d28`, matching the prepared N45AP tree length. These are measured values for **this iPod reference**, not universal iBoot defaults or proven iPhone boot arguments. The private page hash is `00bef963d976a41e515ec0784ae608782077cc54c5716a2cee18d0100463779a`. [Static entry analysis](22-kernel-entry-contract.md) previously inferred the first fields from code; this capture confirms them at a live handoff.

## Enter the unchanged kernel on the A64 model

`run_pinephone_kernel_entry.py` accepts the reviewed private Mach-O, the captured boot-argument page, an Apple-format device tree, and the reviewed PinePhone FDT. It checks the exact 4A102 kernel hash and declared ARMv6 entry, places bounded Mach-O segments in QEMU RAM at `0x50000000`, and relocates the physical boot-argument fields. The offset-`0x14` word is relocated by keeping its observed offset from the reference physical base; its role has not been established. An original ARM64 Image wrapper enters AArch32 SVC and branches to the physical kernel entry at `0x500607ec`. QEMU's raw loader places the kernel, Apple tree and relocated boot-argument page separately. The kernel bytes are unchanged; none of these private outputs are tracked.

The tree placement is based on the actual kernel segment end (`0x663520` relative to its base), rounded to `0x664000`. With the 32,040-byte N45AP tree, the boot arguments and table land at `0x5066c000` and `0x50670000`. With the 35,816-byte M68AP tree, those areas move to `0x50670000` and `0x50674000` so they do not overlap. The diagnostic uses 512 MiB of QEMU `virt` RAM. QEMU's ARM boot loader places its PinePhone FDT at `0x48000000` for this Image/no-initrd layout; the Apple-declared memory span at `0x50000000..0x57400000` stays clear of it and within guest RAM. This is still a partial model, not PinePhone's full RAM or boot firmware. QEMU documents `virt` as a generic virtual board. [QEMU Arm `virt` documentation](https://www.qemu.org/docs/master/system/arm/virt).

For the iPhone/M68AP-tree experiment:

```sh
python3 scripts/run_pinephone_kernel_entry.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --kernel work/iphone-4a102-preparation-001/kernel.raw \
  --reference-bootargs work/native-handoff-007/bootargs.bin \
  --device-tree work/iphone-4a102-preparation-001/DeviceTree.m68ap.img2.raw \
  --pinephone-dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/native-kernel-entry-next
```

The QEMU machine receives the PinePhone FDT; the **unchanged Apple kernel receives the Apple device tree** from its boot arguments. Supplying M68AP data does not turn this partial machine into an iPhone or a full PinePhone. The reference boot-argument page still came from N45AP because M68AP iBoot has not reached a kernel handoff locally. This example uses an archived tree whose CPU clocks are zero. A later [live N45AP capture](29-live-apple-device-tree.md) proves iBoot fills them before kernel handoff; the runner now reports their values.

## Observed execution frontier

The bounded N45AP and M68AP tree runs both translated the physical entry at `0x500607ec`, then the virtual `_arm_init` at `0xc01a27bc`. Both traces reached the ARM1176 PPMR read at `0xc01a2a04`. QEMU's A53 model reported an unsupported CP15 tuple and raised Undefined Instruction; the original kernel exception path then reached a data abort with `DFSR=5`, `DFAR=0x30`. The abort was observed while handling the first exception, so it is not evidence of an independent missing A64 device. Both tree traces were byte identical through this bounded frontier. [Recorded evidence](../validation/pinephone-xnu-entry-2026-09-24.json).

The runner calls this an **entry diagnostic pass** only when the trace contains the physical kernel entry and `_arm_init`, and explicitly records `kernel_booted=false`, `iphone_os_booted=false`, and `native_port_ready=false`. It bounds trace size and time, terminates QEMU after the observed fault, and does not attach storage, network, display or input devices. No Apple logo, verbose console, launchd, SpringBoard, touch, Wi-Fi or modem was observed on this machine. The physical PinePhone was not used and no eMMC image was written.

## Next acceptance test

The first required port change is a real A53 replacement for the PPMR-dependent initialization and reset paths identified in [the kernel trace](22-kernel-entry-contract.md). It must preserve the intended memory attributes and peripheral behavior on A64; returning a fabricated PPMR value in QEMU would leave the native problem unsolved. After that change, rerun this exact handoff with the M68AP tree and capture the next independently observed CPU or board dependency. Continue replacing Samsung interrupt/timer and device drivers with A64 counterparts until the kernel reaches a verified serial console and userspace. A native storage, display and touch path is required before a removable image, and only a validated removable image can support a later eMMC candidate.
