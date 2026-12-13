# 45. XNU reads the modeled PinePhone MMC card and finds its partition

Active issue: AHV-020. The original native MMC adapter now connects the modeled A64 MMC0 controller to the real 4A102 `IOBlockStorageDriver`. In a bounded private run, XNU completed 39 sector reads, started its existing GPT partition driver, published `AppleHV synthetic@1`, and reported `BSD root: disk0s1, major 14, minor 1`. The fixture has no HFS volume. No root filesystem, launchd or user interface booted.

## Class registration and the missing dependency

The original implementation is in `platform/native/pinephone-xnu-storage/`: `nub.c` supplies a named concrete device, `nub_entry.S` adapts legacy stacks, `transfer.c` checks and copies bounded reads, and `complete.S` preserves the measured legacy completion ABI. Kernel functions, inherited method tables and binding addresses are supplied by a private integration. No Apple code, fixed Apple address or firmware-derived patch is in these sources.

The private binary's constructor dispatch establishes the transaction: `preModLoad`, a named `OSMetaClass` constructor, then `postModLoad`. The adapter copies inherited tables at runtime, supplies its own factory, class identity and destruction methods, and implements the 19 abstract storage methods. It checks the registered base class before constructing the subclass. The first successful transaction reported its own class lookup, the correct superclass and exactly one instance. Inherited initialization produced `device-type=Generic`.

The initial `IOResources` parent was not in the service registry at this early phase; `registerService` refused it. A second diagnostic attached under the service root but found no storage-driver candidate. Runtime inspection then showed that `IOBlockStorageDevice`'s base meta was still zero and absent from the class dictionary. Removing the Samsung flash nodes had also removed the normal demand for its prelinked IOStorageFamily dependency. The private bootstrap now uses XNU's existing prelinked-module loader to load `com.apple.iokit.IOStorageFamily` before registering the original class. The module initializes its own classes and matching personality. The existing driver then attaches, starts, publishes media and issues real read requests.

This dependency is determined from the actual private kernel and its embedded personality. The pinned [IOStorageFamily-89 source](https://github.com/apple-oss-distributions/IOStorageFamily/tree/IOStorageFamily-89) corroborates the `Generic`/`IOBlockStorageDevice` match and logical storage interface. Its newer read overload does not replace the measured legacy ABI.

## Reads and deferred completion

The provider maps MMC0 through the kernel mapper and runs the existing original SDSC PIO transport. It checks each command/data status, copies exactly 512 bytes through the actual `IOMemoryDescriptor::writeBytes`, and delivers the completion through the original legacy bridge. Per-sector FNV-1a values in UART are checked against the input card; they are diagnostic consistency checks, not cryptographic authentication. The adapter reports the fixture's 512-byte geometry and write protection, rejects writes and malformed requests, and retains one outstanding completion slot. The generic transfer helper supports bounded multi-sector requests; this diagnostic deliberately advertises one sector per transfer.

The first implementation completed reads synchronously. It read sectors 0–16 correctly, but the driver's next-chunk callback reentered the provider before prior frames unwound. The next request faulted at the kernel-stack boundary. Increasing transfer size would only change the depth, so the adapter instead queues successful completions on one preallocated XNU thread call. Each worker snapshots callback arguments before releasing the pending slot. Reentrant requests can queue the next callback without retaining the previous transfer stack. Failed PIO/copy operations return an immediate error without queuing a completion. The descriptor is used only while the provider call is active; the queued record contains completion arguments, not a retained descriptor.

The unchanged one-sector request limit then completed 39 reads with no panic or Undefined Instruction exception. The 98 previously observed page-stepping Data Aborts remained; their cause is still unresolved. The existing `IOGUIDPartitionScheme` parsed the header and entry table, registered the synthetic partition, and XNU selected it for root probing. Its later reads of partition-relative sector 2 encountered zeros because this is a transport fixture, not an HFS filesystem.

## Negative control and staging

A second read-only card differs only in the signature byte of each GPT header. All seven reads and descriptor completions succeeded with the changed data. XNU rejected GPT and did not publish the synthetic GPT partition. Its older FDisk driver instead exposed the protective MBR as `Untitled 1`; this fallback was observed and is not counted as GPT success. Neither card was changed by QEMU: both used snapshot mode and before/after hashes match.

The original module outgrew the small gap used by the RTC experiment. The private layout reserves 16 KiB for it, moves the unchanged Apple tree and boot arguments together, adjusts `topOfKernelData`, and rebuilds the original handoff with the corresponding bootargs pointer. The 7,144-byte linked module and its state executed in the new range. All original firmware inputs remain preserved; private bindings and staged-memory substitutions stay under ignored `work/`. This is a diagnostic integration, not a packaged loadable kext or flash image.

## Reproduction and next gate

Build the original relocatable adapter without Apple inputs:

```sh
python3 scripts/build_pinephone_xnu_mmc.py --out work/xnu-mmc-build-next
make test
python3 scripts/audit_repo.py
```

The [compact evidence](../validation/pinephone-native-mmc-storage.json) binds the source build, private staging and positive/negative runtime records. The report checker validates request order, host sector checksums, exact copy/completion counts and GPT-specific observations. A standalone build or passing synthetic test alone does not establish kernel integration.

Next acceptance: construct an isolated HFS root-volume image, support its actual capacity, and mount it through this MMC provider. Writable data, concurrency under filesystem load, SDHC/eMMC protocols, physical clocks/DMA, power management and unload are unimplemented. The single pending request slot can reject concurrent requests; this has not been validated under userspace I/O load. The full PinePhone model, physical phone execution, original iPhone boot, display/touch, apps, Wi-Fi and modem remain separate open gates.
