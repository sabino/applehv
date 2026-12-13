# 40. XNU Samsung storage-node isolation and the next barrier

Active issue: AHV-020. Date: 24 September 2026. This is a private 4A102 N45AP XNU diagnostic on the partial PinePhone QEMU machine. It is **not** an A64 storage driver, a native OS boot, an iPhone M68AP run or a flashable image.

The power-isolated Apple tree has two siblings named `device-tree/arm-io/flash-controller0`. Their exact `device_type`/`compatible` pairs are `fmc`/`fmc,s5l8900x` and `rsecc`/`rsecc,s5l8900x`; the FMC node contains `disk@FF`. A path-only removal would be ambiguous. The byte-preserving tree editor now accepts an exact property selector and rejects zero or multiple matches. The synthetic regression verifies both the ambiguity and that each qualified edit preserves the other sibling and unrelated nodes.

`scripts/prepare_pinephone_storage_tree_diagnostic.py` requires the observed N45AP identity, both storage nodes, matching boot-argument tree length, ignored `work/` paths and exact input hashes. It removes both Samsung nodes from a **new copy**, updates only the boot arguments' length word and refuses an existing output directory. The original power-isolated tree and boot arguments were preserved. The result is 30,364 bytes, 1,312 bytes shorter. It intentionally omits storage; the final A64 tree needs a real MMC/eMMC node and native XNU driver.

The source-tracked bounded runner uses the same private staged 4A102 kernel diagnostic, QEMU A53 machine, A64 DTB, timer/SGI handoff and optional disposable synthetic SD card. QEMU receives the card with `snapshot=on`. With the card, a ten-second run printed 20,494 UART bytes and timed out with no root-mount marker or `launchd`. The last UART line is `AppleMBX: Detected mbx,s5l8900x.  SupportsWriteCombining: true`. A twenty-second run **without** a card produced the identical UART SHA-256, so the visible stall is independent of card presence in this comparison. QEMU's timer FIQ and IRQ activity continued. The with-card trace recorded 98 Data Aborts at 98 distinct virtual addresses, from `0xef3a2000` to `0xf25c0000`; many addresses step by 4 KiB. These faults persist without the Samsung flash nodes and cannot by themselves be attributed to flash MMIO. QEMU also reported eight unsupported pflash command sequences from other legacy NOR behavior.

A QEMU monitor sample after the last UART line showed the AArch32 CPU in kernel code at `0xc006104c` and then `0xc0061630`, rather than proving it was spinning in the MBX driver. The MBX line is therefore the **last visible progress**, not a confirmed root cause. There is no proof that the synthetic card was read by XNU; only the separate [original AArch32 probe](39-pinephone-a32-mmc-gpt-transport.md) has read it. The private traces and original inputs remain under ignored `work/`; [compact evidence](../validation/pinephone-xnu-storage-isolation-2026-09-24.json) contains their hashes and observations.

Recreate the isolated tree from the already private power diagnostic with a **new** output directory:

```sh
python3 scripts/prepare_pinephone_storage_tree_diagnostic.py \
  --source-tree work/pinephone-power-tree-001/device-tree-power-diagnostic.bin \
  --expect-tree-sha256 2009091bffd25fc98d50507249ef3f31256b17f94f8c93723a401709b9ba8960 \
  --source-bootargs work/pinephone-power-tree-001/bootargs-power-diagnostic.bin \
  --expect-bootargs-sha256 1f3e29093e0eef68b4471924d50b26681c52775c719f4a360e12f108f0182ad4 \
  --out work/pinephone-storage-tree-next
```

Run the bounded diagnostic after substituting that new directory and its reported hashes, with a new evidence directory:

```sh
python3 scripts/run_pinephone_xnu_tree_diagnostic.py \
  vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --image work/native-kernel-entry-019/Image \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --kernel work/native-xnu-sgi-004/kernel-memory-diagnostic.bin \
  --expect-kernel-sha256 ba894fab59fba1c4ac2a0b2f46bd3bd886490d4252ce25005a1e00dc24292277 \
  --tree work/pinephone-storage-tree-001/device-tree-storage-diagnostic.bin \
  --expect-tree-sha256 2a2618b2d28f9f4e54e80f6c212d33fee62ea0c6e5f0d1a8e2a6913ced71a7cf \
  --bootargs work/pinephone-storage-tree-001/bootargs-storage-diagnostic.bin \
  --expect-bootargs-sha256 12973af9c17d92ea8e0847f566457b40bd4e5cc8c367684154a16dc73e40f1a6 \
  --card work/pinephone-a32-mmc-gpt-004/synthetic-sd.img \
  --out work/native-xnu-storage-isolation-next --timeout 10
```

Next implementation gate: bridge the tested A64 MMC0 transport to the observed [4A102 IOStorageFamily ABI](38-xnu-933-storage-adapter-boundary.md) so XNU publishes an actual block device and its existing partition matcher reads a synthetic GPT sector. Keep the tree diagnostic separate from that native adapter. Inspect the MBX/display wait with a register or call-path trace, then provide an A64 framebuffer path rather than treating another removed node as a graphics implementation. After the N45AP XNU platform path mounts a disposable root and reaches userspace, repeat the handoff with the actual M68AP iPhone 1.1.4 board tree and phone-specific drivers. Touch, persistent storage, Wi-Fi and modem remain separate acceptance gates before any removable or eMMC test image.

## Later diagnosis

[Chapter 43](43-pinephone-native-calendar.md) supersedes the short-run frontier: the last MBX line was followed by two finite waits for IORTC, not a demonstrated graphics deadlock. The longer baseline reaches the root-disk wait; the native calendar adaptation reaches it within a five-second run. Storage publication remains missing.
