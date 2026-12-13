# 46. Real HFS root volume on the PinePhone QEMU diagnostic

Active issue: AHV-020. The private 4A102 kernel now reads the original iPod touch 1.1.4 HFSX root volume through the native A64 MMC adapter. Debugger observation proves that its unchanged `vfs_mountroot` returns zero. Startup then waits in the original Apple platform's `SecureRootName` handshake, before installing the root vnode or starting launchd. This is a successful filesystem mount phase, not a completed OS boot or a physical PinePhone result.

## Image construction and capacity

`scripts/build_pinephone_hfs_card.py` takes an existing raw HFS+/HFSX file and creates a new regular disk image under ignored `work/`. It validates the volume signature/version and exact allocation-block geometry, places the byte-preserved volume in an Apple HFS GPT partition at LBA 2048, writes primary/backup GPT tables with CRCs, and rounds the virtual card to a supported power-of-two size. It streams source hashes before, during and after copying, preserves the source, refuses existing or symlinked output paths, and never writes a physical device. This is a filesystem wrapper, not an IPSW extractor or a flash utility.

The existing private iPod volume is 293,588,992 bytes (HFSX, 4,096-byte allocation blocks, 71,677 blocks). Its partition occupies LBAs 2048–575463 of a 512 MiB virtual card. The original iPhone volume is a separate future integration input; this run uses the iPod root filesystem and previously adapted common kernel.

The original MMC transport now requests CMD9 before selecting the SDSC card. A bounded CSD-v1 decoder derives capacity from the modeled controller's response-register order, rejects SDHC/unsupported geometry and capacities above 1 GiB, and the native provider refuses to publish a card whose reported capacity differs from its explicit private binding. The active source evidence is the pinned `vendor/qemu-ios/hw/sd/sd.c` CSD generator and `hw/sd/allwinner-sdhost.c` long-response mapping. This establishes the emulator contract; physical initialization, clock/reset and signal timing remain untested.

## Executed evidence

- The updated 64 MiB diagnostic repeats all 39 reads and GPT discovery.
- The 512 MiB card reports 1,048,576 sectors, matching the binding. XNU discovers the HFS partition and performs 80 complete sector reads. Each controller result, descriptor copy, deferred completion and sector checksum matches the card. The checker validates GPT CRCs, Apple HFS type and exact HFSX geometry; it does **not** infer a mount from these observations.
- A 65-second unchanged-input run stops at the same frontier. All inputs and the disk image retain their hashes; the pre-existing 98 Data Aborts remain, with no Undefined Instruction or panic.
- A separate mismatch run supplies the 512 MiB card to the 64 MiB binding. The provider detects the discrepancy before attaching or issuing sector reads.
- The synthetic MMC write/read experiment still passes across separate QEMU processes after the CMD9 change; its whole-card comparison confines the write to the designated synthetic sector.

Private debugger stops distinguish the filesystem mount from later startup. At the return into BSD initialization, `vfs_mountroot` has returned zero and the mount list is nonnull. A bounded memory capture contains the filesystem name `hfs` and mount source `root_device`. The root-vnode global is still zero because the later `VFS_ROOT` call has not executed.

The next call, `IOSecureBSDRoot`, finds an existing platform object and dispatches `SecureRootName`. Its platform state changes to request-pending, completion-unset; execution reaches its wait loop. The existing Apple tree retains `secure-root-prefix=md`. The kernel's AppleARMPE implementation expects a `SecureRoot` service callback to complete this handshake, with the embedded Samsung AES service participating. No result flag, callback return, security decision or Apple filesystem code was substituted in this experiment.

Further breakpoints reach the concrete `AppleS5L8900XAES::start` and its call to `IOFilterInterruptEventSource::filterInterruptEventSource`. A separate 35-second run does not reach that call's return. The inherited accelerator startup, which participates in the secure-root handshake, has not been reached. This narrows the next investigation to interrupt-source creation/controller discovery; the exact missing controller behavior is not yet proven.

QEMU's AArch64 GDB register packet exposes stale AArch64 registers while this guest executes AArch32. The debugger evidence therefore uses `monitor info registers` and validates actual `R15`/`R00`; the displayed GDB `$pc` alone is not reliable. Breakpoints are removed before continuing. All debugger runs are bounded, and timeouts are retained as incomplete observations rather than success.

## Reproduction and next acceptance

```sh
python3 scripts/build_pinephone_hfs_card.py --volume /path/to/existing/raw-volume.hfs --out work/hfs-card-next
python3 scripts/build_pinephone_xnu_mmc.py --out work/mmc-build-next
make test
python3 scripts/audit_repo.py
```

The private kernel bindings, staged-memory adaptations and runtime commands remain under `work/`; these build commands alone do not recreate the full kernel integration. [Compact evidence](../validation/pinephone-hfs-root-mount.json) binds the relevant artifacts and limits.

Next acceptance: identify and implement the missing platform behavior behind the post-mount handshake, observe root-vnode installation, and reach the real init executable loader. Then validate userspace instruction/MMU behavior, writable data and boot services. The driver still has one pending completion slot, one-sector requests and read-only media. No launchd, SpringBoard, native display/touch, Wi-Fi, modem, physical boot image or eMMC write is established.

A future end-to-end image tool should verify IPSW/build/device compatibility, extract private inputs, select explicitly versioned adaptations, assemble boot/root/data storage and produce a provenance manifest. Physical-device backup and flashing must remain a separate reviewed action. A QEMU disk file is sufficient for the current work; raw eMMC passthrough would not improve controller fidelity.

The [IRQ registration follow-up](47-pinephone-native-irq-registration.md) identifies the controller wait, preserves native timer delivery through CPU startup, and narrows the remaining AES wait to the removed power provider.
