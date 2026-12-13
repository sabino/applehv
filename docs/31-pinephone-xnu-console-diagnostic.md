# 31. First 4A102 kernel text on the PinePhone QEMU contract

Active issue: AHV-020. Date: 24 September 2026. **A private diagnostic copy of the 4A102 kernel printed its real early boot text through the modeled A64 UART. This is not a native XNU port or an iPhone OS boot.** The original kernel file, live iPod tree and QEMU-iOS iPod reference were left unchanged.

## A byte-preserving tree experiment

The live N45AP tree contains nonzero bytes after some null-terminated property names. Parsing and canonically serializing it changes 43 name-field bytes despite preserving all parsed properties; no value or padding byte changed in that comparison. `replace_apple_property_bytes` now copies the original flat tree and replaces only an existing, equal-length value at a unique node path. Synthetic tests verify that unrelated name fields and padding survive. `serialize_apple_tree` separately supports constructing original trees and documents its zero-padding behavior.

The source-tracked [diagnostic preparer](../scripts/prepare_pinephone_apple_tree_diagnostic.py) requires a selected source SHA-256, a passing AArch32 QEMU timer report and a new output directory under ignored `work/`. It changes three fields in a **private work copy** of the live N45AP tree:

| Field | Live iPod input | Partial PinePhone QEMU diagnostic |
| --- | --- | --- |
| CPU timebase | 6,000,000 Hz | Measured QEMU `CNTFRQ`: 62,500,000 Hz |
| First `arm-io` physical parent | `0x38000000` | `0x01c00000` |
| `uart0` register offset | `0x04c00000` | `0x00028000` |

Only nine bytes differ in the resulting 32,040-byte tree because some bytes of the new values match the originals. A fresh run produced SHA-256 `43bfe0f0da086e48ed24fe484ee7b12b64bc104581505f5ccebf0b0d0e112966`, identical to the preceding manual diagnostic work copy. It retains the N45AP identity and Samsung timer, interrupt, storage and other nodes. It is **not** a PinePhone device tree or a firmware image. The real A64 UART0 address and 32-bit register access come from the [upstream Allwinner A64 device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi), and the QEMU counter value comes from the [local AArch32 run](../validation/pinephone-qemu-a32-timebase-2026-09-24.json). The physical phone's timer frequency remains unmeasured.

Reproduce the tree locally with private inputs:

```sh
python3 scripts/prepare_pinephone_apple_tree_diagnostic.py \
  --source-tree work/native-handoff-010/device-tree-live.bin \
  --expect-sha256 79677294f45ddf2da40fcadf8935fed1df8407a4c38deab17b1e777b515af9eb \
  --timer-report work/pinephone-a32-irq-probe-006/report.json \
  --out work/pinephone-apple-tree-next
```

The existing unchanged-kernel entry runner accepted this derived tree, reported the 62.5 MHz clock and again stopped at the ARM1176 PPMR Undefined exception (`work/native-kernel-entry-019/report.json`). Thus the tree edits alone do not remove the first CPU incompatibility.

## Private console diagnostic

To expose the next boundary, an ignored **private staged-memory copy** used the earlier one-instruction PPMR-read substitution and an original A64 UART transmit routine in place of the Samsung `_uart_putc` body. These modifications are not in the tracked tree and are not a native replacement for PPMR, reset or console initialization. The current routine polls the mapped A64 UART line-status register at virtual `0xe0000014` and writes a 32-bit value to its transmit register at `0xe0000000`. QEMU monitor reads showed that virtual status address and physical `0x01c28014` both returned `0x60` with the derived tree. The 32-bit width follows the A64 device-tree binding rather than relying on QEMU's tolerance of byte writes.

The bounded four-second QEMU run (`work/native-kernel-frontier-023/report.json`) emitted 239 UART bytes, including the 4A102 Darwin 9.0.0d1 banner, timeslicing quantum, VM page counts and `mig_table_max_displ = 79`. The trace recorded no exception. An earlier twelve-second run with a byte-write diagnostic emitted the same 239 bytes and no later line; three later register samples were in scheduler functions. The trace also translated the original Samsung interrupt setup and decrementer write functions. **This suggests the missing native A64 timer/interrupt route is a current progress gate; it does not prove that it is the only gate.** No launchd, root mount, SpringBoard, display, touch, Wi-Fi or modem was reached in this machine. [Compact result](../validation/pinephone-qemu-kernel-console-2026-09-24.json).

## Next acceptance

Replace the PPMR-dependent entry and reset behavior with an A53 memory-attribute/reset path, connect a native UART implementation through a maintainable kernel integration boundary, and replace the Samsung timebase/decrementer and interrupt path with the A53 physical timer and A64 GIC. The next measured result should show an actual timer interrupt handled by the XNU exception path and continued kernel text, using a PinePhone-specific Apple tree that no longer advertises Samsung hardware. The M68AP live iPhone handoff remains a separate capture and boot gate. No PinePhone image or eMMC write is justified by this diagnostic.
