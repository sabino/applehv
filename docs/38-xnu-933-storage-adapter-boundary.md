# 38. Storage interface for a PinePhone XNU adapter

Active issue: AHV-020. Date: 24 September 2026. The original AArch32 [MMC0 probe](37-pinephone-a32-mmc-sector-probe.md) proves one QEMU sector read outside XNU. The existing 4A102 kernel diagnostic still binds Samsung NAND and has no A64 storage driver. This chapter identifies the first IOKit interface to implement, without claiming an Apple kernel boot or ABI-compatible module.

Apple's open source `IOStorageFamily-89` tag is a useful version-matched reference: its `Info.plist` says 1.5.2, the version printed for `com.apple.iokit.IOStorageFamily` in the private 4A102 kernel backtrace. [Historical Apple release](https://github.com/apple-oss-distributions/IOStorageFamily/tree/IOStorageFamily-89), [its bundle metadata](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-89/Info.plist). The checkout is pinned to commit `e34c48dcd1240b0dd0f6461585893ffda3655af0` under ignored `vendor/iostoragefamily-1_5_2/`; [the source lock](../integrations/sources.json) records its tree hash. This is APSL 2.0 source, kept separate from the MIT project. Version equality is useful evidence, but does not prove the embedded ARM binary has an identical C++ ABI or unchanged methods.

The 1.5.2 storage personality binds `IOBlockStorageDriver` to a provider of class `IOBlockStorageDevice` with `device-type=Generic`. `IOBlockStorageDevice::init` sets that property. The historical `IOBlockStorageDriver::start` opens the provider and calls `handleStart`; its startup queries removability and related properties. `recordMediaParameters` asks for block size, highest valid block and write-protection state. The public source's request path calls the newer `doAsyncReadWrite` overload with an `IOMemoryDescriptor`, block number/count, attributes and completion pointers. [Device interface](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-89/IOBlockStorageDevice.h), [driver implementation](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-89/IOBlockStorageDriver.cpp). The class also declares older read/write overloads; the embedded ARM code determines which overload this port needs first.

The intended native path is:

```text
A64 MMC0 controller -> original PinePhone transport driver
                   -> IOBlockStorageDevice-compatible nub
                   -> existing IOBlockStorageDriver in 4A102 kernel
                   -> IOMedia / partition matcher -> root volume
```

First accept an original driver against a synthetic, disposable QEMU card: initialization publishes one block device, reports 512-byte blocks and card capacity, handles one read and one explicit error, and lets the existing partition matcher inspect a synthetic partition header. Do not report a root mount from a registry attach alone. Then supply a private 4A102 root volume and require actual filesystem mount and `launchd` execution. The Samsung `flash-controller0` node in the diagnostic Apple tree must be replaced by a reviewed native MMC provider description; suppressing it for isolation does not implement storage. A board boot chain, MMC2 eMMC, writes/persistence, display, touch, Wi-Fi and modem remain distinct requirements before an image can be offered for later eMMC testing.

The [outside-XNU GPT probe](39-pinephone-a32-mmc-gpt-transport.md) now supplies a disposable partitioned card and a minimal original MMC PIO transport. It confirms three CPU-side reads and negative controls; it does not satisfy the IOKit publication or Apple partition-matcher acceptance above.

The Ghidra MCP was available in this run. Its raw ARMv6 4A102 import has a completed analysis/string index and finds `IOBlockStorageDevice`, `IOBlockStorageDriver` and `AppleS5L8900XADMFMC` strings. The analyzed private `kernel.raw` hashes to `82e538d71c8d867566f26678f08e8ecf27b74eab8e6a9e2ec30608ebbbcf2b5f`. Ghidra decompilation at `c0455a0c` shows an `OSMetaClass` constructor for `IOBlockStorageDevice`, parent `IOService`, instance size `0x54`; the initializer at `c04557f4` sets `device-type` to `Generic`. At `c0458b28`, the `IOBlockStorageDriver` meta-class constructor supplies size `0xd0`. The device constructor at `c0455714` installs a vtable pointer at `c0461004`. Symbol search for `IOBlockStorageDevice` returned no function symbol because the imported kernel is stripped. No Ghidra annotations or Apple binaries were written into this repository.

The embedded ARM driver establishes several provider vtable slots directly:

| Slot offset | Embedded caller | Observed role |
| --- | --- | --- |
| `0x378` | `c045760c` | Block size |
| `0x38c` | `c045760c` | Highest valid block |
| `0x39c` | `c045760c` | Write protection |
| `0x398` | `c0456da4` | Removability |
| `0x3a0` | `c0456b8c` | Legacy asynchronous read/write, with `UInt64` block/count and completion passed by value |

The method at `c0455938`, present at slot `0x3a0` in the base device vtable, checks that both 64-bit block values fit in 32 bits and falls back to slot `0x34c`; the latter's base implementation returns unsupported. The embedded `IOBlockStorageDriver::executeRequest` equivalent at `c0456b8c` calls provider slot `0x3a0` with that older completion layout. That is stronger evidence for the immediate adapter ABI than the public source's newer attributes-pointer call. An original A64 transport subclass should implement the observed slots first, then verify every required pure virtual slot and the ARM calling convention against actual call sites. The source tag remains useful for semantics, but matching its version string alone would have selected the wrong read signature.

The subsequent [24-slot vtable check](41-4a102-block-device-vtable.md) verified the full suffix from `0x34c` through `0x3a8` against the hash-pinned private Mach-O. Nineteen consecutive entries are pure virtual and follow the public header's method order. This constrains the subclass surface; it does not build or load a driver.
