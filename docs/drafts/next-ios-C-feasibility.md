# Candidate C: 16H81 on iPhone 5s / iPhone 6

Read-only inspection, 7 October 2026. No boot, phone access, porting, signature or FairPlay modification, activation state change, or Apple activation/service request was performed. Official archive downloads and ignored extraction are the owner-approved inspection exception. This draft is an input to the ranked study, not acceptance of a native port.

## Inputs and provenance

The IPSW index selected exactly iOS 12.5.7 / 16H81, even though newer releases may exist. iPhone6,1 and iPhone6,2 share the same official archive. The originals are retained under ignored `work/next-ios-feasibility-20261007-001/C/`.

| Input | Size | SHA-256 |
| --- | ---: | --- |
| iPhone 5s IPSW (`iPhone_4.0_64bit_12.5.7_16H81_Restore.ipsw`) | 3,014,914,207 | `294f0eb47b5d9692e46039484be27638869647596e3101edbcb7281eb3f883c2` |
| iPhone 6 IPSW (`iPhone_4.7_12.5.7_16H81_Restore.ipsw`) | 3,031,150,892 | `7c10ff0e4cdbe24f33012e47e8458a8ae8c858f2e3dbfce766c196f5d229cadb` |
| Decoded 5s kernelcache | see `5s/kernel-static.json` | `981d1b230a946991bd8ae723d719d0d8ec93bf5b7aa6f9189c52f9fcfeaf0e96` |
| Decoded 6 kernelcache | see `6/kernel-static.json` | `0fc2cd391596c37f3a584f845790014361320addff45d54fee931e102db86d2f` |
| 5s APFS restore DMG | 2,861,022,462 | `8f8a4157e834db68facc3a761b5b19ffa6edbd27a7875916f405d23ea6cf8b96` |
| 5s arm64 dyld cache | 1,274,118,144 | `9ebb993d2a63cdb4784ead6519ed02a924234628169554addf2742e5c6718222` |

Official archive provenance is in `iphone5s-16H81.ipsw.receipt.json` and `iphone6-16H81.ipsw.receipt.json`. Component extraction uses blacktop's primary-source `ipsw` release v3.1.732; its release archive checksum matches upstream checksums (`4cd0dd7fda95139a0c1c91356747a3db71a49e8fe3e1e62775a747cf37642825`). Both decoded kernels identify `Darwin Kernel Version 18.7.0`, `xnu-4903.272.5~1`, built 19 August 2022; build variants are `RELEASE_ARM64_S5L8960X` (5s) and `RELEASE_ARM64_T7000` (6).

## CPU/MMU: the 4 KB assumption is confirmed for these exact kernels

This is actual firmware instruction evidence, not inference from the CPU family or public source. The stripped Mach-O kernels have seven TCR_EL1 write sites each. At the exception-entry sites, both build the full constant `0x00000022a51a251a`; the return path uses `0x00000022a51b251a`. TG0 bits 15:14 are `00` and TG1 bits 31:30 are `10`: both translation regimes use 4 KB granules. The startup code separately allocates successive `0x1000` table pages, uses 512 entries and maps 2 MiB blocks. This clears the PinePhone A53's missing-16-KB-granule gate for **these builds**, not for arbitrary later arm64 iOS.

| Firmware | TCR example | Startup mapping |
| --- | --- | --- |
| 5s | `0xfffffff0075a041c`; return `0xfffffff0075a1968` | entry `0xfffffff0075a50a0` branches to `0xfffffff0075a7058`; table-page increment at `0xfffffff0075a7110` |
| 6 | `0xfffffff00767441c`; return `0xfffffff007675968` | entry `0xfffffff0076790a0` branches to `0xfffffff00767b058`; table-page increment at `0xfffffff00767b110` |

Receipts: `C/{5s,6}/kernel-static.json`, `tcr-ADDRESS.txt`, `startup-disasm.txt`. No static observation is presented as an executed kernel result.

Executable-section scans find architected `CNTPCT_EL0`, `CNTP_TVAL_EL0`, `CNTP_CTL_EL0`, `CNTKCTL_EL1` accesses, plus ACTLR_EL1 and many implementation-defined `S3_*_C15_*_0` accesses. Both contain the S3_0_C15_C{0,1,2,3,4,5,8}_0 family; A8 also C7. Performance/debug-related families include S3_1/S3_2/S3_3/S3_4/S3_5/S3_6 C15 accesses. `sysregs-summary.json` records counts, instruction addresses and decoded operands. This is a conservative executable inventory: reachability and exact Apple register semantics remain separate tasks. Root startup sets OSLAR_EL1, DAIF, VBAR_EL1, TPIDRRO_EL0 and both SP banks; boot argument fields and 64-bit register state differ from the current AArch32 initializer.

Both executable inventories also contain optional ARM crypto instructions: AESE (888 sites), AESMC (810), AESD (96), AESIMC (77), recorded in `aes-isa.json`. First AESE addresses are A7 `0xfffffff007d6ad38`, A8 `0xfffffff007e15438`. These counts prove instructions are present, not that every routine is reached. The future CPU gate must read the actual A64 instruction-feature registers and prove dispatch/fallback if an extension is absent; a generic A53 label is not proof that all optional instructions work.

EL2 is not a universal undefined-instruction catcher. Architectural register operations have their specific trap controls; Apple implementation-defined register accesses need checking against the A53's allocated encodings and HCR_EL2 TIDCP rules. An instruction that simply becomes UNDEFINED on A53 need not yield a useful EL2 system-register trap. There is no evidence here that all listed operations can safely be ignored. No newer A10+ KTRR/PPL/PAC assumptions are applied to these A7/A8 kernels.

## Interrupt, timer and UART ABI

The actual decoded DeviceTrees (`dtree-n51.json`, `dtree-n61.json`) use `aic,1` / `AppleInterruptController`, with two main CPUs. The AIC node has a 1 MiB window and a separate `aic-timebase` page. `AppleSamsungSerial` matches `uart-1,samsung`; the boot-console UART is Samsung-style, not the PinePhone's A64 UART. The native port must supply fresh exact-build exception/interrupt/timer and serial bindings to GICv2, the A64 architected timer and UART. Reusing 32-bit entry stubs or Apple UART MMIO addresses would be wrong.

The ARM-IO `reg` values are relative windows; preserve parent bus ranges when interpreting physical addresses. A7 SEP has interrupts 45/44/47/46; A8 has 98/97/100/99. Those are AIC interrupt numbers, not A64 IRQ numbers.

## SEP / keybags: software AES is insufficient

Both actual kernels include `AppleSEPManager`, `AppleSEPKeyStore`, `AppleSEPCredentialManager`, `AppleMesaSEPDriver`, `AppleEffaceableStorage` and `IOCryptoAcceleratorFamily`. `AppleSEPManager` matches `AppleA7IOPNub` named `iop-nub,sep`; the DeviceTree SEP parent is `iop,s5l8960x` and has a child `iop-sep-nub`. `AppleSEPKeyStore` publishes `AppleKeyStore` / `AppleKeyStoreUserClient` and links to the SEP manager and slave-processor framework, not merely an AES cipher provider. Both also include APFS 945.272.3.

Verified null-endpoint control flow is especially significant. A7 at `0xfffffff008420e60` loads the key-store endpoint at object offset `0x168`; null falls through the `no SEP endpoint` assertion at `0xfffffff008420e68` and its kernel assertion call at `0xfffffff008420e70`. A8 has the equivalent at `0xfffffff0084818d8` / `...18e0` / `...18e8`. The subsequent `no-effaceable-storage` property on `IODeviceTree:/defaults` selects a diagnostic fake wrapping key at A7 `0xfffffff008420f08` / A8 `0xfffffff008481980`. It is **downstream of the endpoint requirement**, so that diagnostic is not a SEP-free keybag implementation. Receipts `sep-xrefs.json`, `sep-xref-ADDRESS.txt`, `effaceable-selection-full.txt`, `assertion-target.txt` preserve the bounded branch contexts privately.

The keybag-create user-client path retries the `-1` result a bounded number of times and retains other errors (A7 around `0xfffffff008427448`–`...74b0`, A8 `0xfffffff008487ec0`–`...7f28`). Provider metadata alone does not prove the precise launchd stall or earliest missing-SEP failure; no missing-SEP boot was run. Firm conclusions are that SEP-backed keybag/credential operations and biometric service matching need a real compatible endpoint, and that dropping an AES service in place cannot fulfill this contract. Fresh synthetic private data would avoid reusing a real device's secrets but would not provide SEP IPC, class-key lifetime, wrapping, lock-state or authenticated endpoint semantics.

There is also direct stock userland dependency evidence. The 5s `MobileKeyBag` slice (SHA-256 `b3a9cb87c4c99d463b961fffa5d3df9e10a1f52fca0485d1337d1bf7ba24fec3`) contains `get_aks_client_connection()`, the `IOService:/IOResources/AppleKeyStore` path and exact `AppleKeyStore` service name. Its connection helper at `0x1837e9ba4` first resolves and opens the user client, falls back to service matching/notification, runs its runloop for 30 seconds when no connection appears (`0x1837e9cf4`), and returns the connection handle at `0x1837e9d60`. It does not substitute software AES for a missing service. The same slice exposes `aks_create_bag`, `aks_load_bag`, `aks_get_lock_state`, `aks_unlock_bag` and volume-keybag-cookie operations. Decompressed `keybagd` has explicit APFS volume-payload/cookie handling and errors for missing keybags. These are static call-path receipts, not an executed missing-SEP launchd test.

Apple's [Secure Enclave description](https://support.apple.com/guide/security/sec59b0b31ff/web) and [keybag documentation](https://support.apple.com/guide/security/sec6483d5760/web) support the architectural role; actual build evidence above establishes its local client dependency. Modern features in those documents are not presumed present on A7/A8.

## GPU: real CPU compositing survives in the inspected 5s userland

Actual kext metadata requires IOMobileGraphicsFamily and IOAcceleratorFamily2. A7's `AGXG3` publishes `AGXAcceleratorG3_B0`, IOGLESBundleName `AGXGLDriver` and Metal plugin `AGXMetalA7`; A8 has `AGXG4P`. This confirms stock GPU providers but does not make GPU compositing mandatory.

The 5s root is actual APFS (7z identifies `5.apfs`, cluster 4,096 bytes, volume `PeaceUpdate16H81.N51N53N69N69uOS.apfs`). Its extracted 1,274,118,144-byte arm64 cache contains QuartzCore 701.14. The inspected extracted QuartzCore is 3,448,576 bytes, SHA-256 `dba8339808d1b0bbcff4d866116fafe7c341dc67b57e6ac3aa65e45e3e8f4b53`. Bounded disassembly establishes this selection chain:

1. `CA::WindowServer::EAGLServer::renderer()` at `0x18530bdac` attempts `MTLCreateSystemDefaultDevice()` and then a Metal context if a device exists. The confirmed clean failure route is **default Metal device returns NULL**; it then checks the cached `CA_ENABLE_OGL` flag at `0x1ba567100` (`0x18530be88` onward). A nonnull Metal device followed by context-creation failure is not proven to fall back safely: that branch creates a renderer wrapper and later dereferences the context.
2. Constructor code at `0x18530c9b8` obtains `getenv("CA_ENABLE_OGL")`, converts the value to an integer and caches the nonzero result; unset defaults to enabled. A value of `0` disables **the GLES attempt only**. It does not turn off the initial Metal device/context lookup. No `CA_ENABLE_METAL`, `CA_AUTO_ENABLE_OGL` or `CA_ENABLE_MBX2D` selector string occurs in this inspected QuartzCore slice.
3. With **`MTLCreateSystemDefaultDevice()==NULL` and `CA_ENABLE_OGL=0`**, `EAGLServer::renderer()` returns a null hardware renderer. `EAGLServer::render_update()` branches at `0x18530bc18` to the original base implementation at `0x185447e2c`.
4. The base implementation calls `Server::sw_renderer()` (`0x185447f90`). It allocates a real `0x6720`-byte `SWContext`, installs its vtable, and renders through `Display::render_display()`. The slice also has genuine `SWContext::draw_elements()` (`0x18537b37c`), texture sampling, `create_surface_from_iosurface()` (`0x18537cce0`) and destination-pixel support; this is not the separate no-op `NullContext`.
5. First software-renderer allocation generates a simulated-crash diagnostic. `CASimulateCrash()` at `0x1853ab2a0` calls CrashReporterSupport's `_SimulateCrash` at `0x183723d88`, frees its temporary data and normally returns at `0x1853ab344`; the caller continues to return the software renderer. The warning string alone therefore does not establish fatal software-renderer rejection.

The decompressed stock `backboardd` imports `CAWindowServer`, `CADisplay`, `CARenderServerRenderDisplay`, IOMobileFramebuffer and IOSurface. Its launchd plist advertises `com.apple.CARenderServer`. That connects this library to the stock UI server. The renderer chain is **static feasibility evidence**, not a boot or measured performance result: absent-GPU device discovery may have waits elsewhere, real display/IOSurface user clients still need matching, effects and applications can independently require GLES/Metal, and the first future QEMU UI gate must prove the path on actual stock clients.

Receipts: `quartz-xrefs.json`, `context-selection.txt`, `EAGLServer-renderer.txt`, `EAGLServer-fallback.txt`, `render-update-fallback.txt`, `server-software.txt`, `simulate-crash.txt`, and symbol-resolution receipts. Daemons were decoded from bounded decmpfs type-4/resource-fork zlib chunks, with exact size/hash checks. `backboardd` SHA-256 is `355dcbd7ffcbf484ed8a5e888b6d03bd7a3ae4d1f67a8f188af639eaecff8f80`.

The first `ipsw extract --dyld` mount route failed because Linux loop devices were unavailable; no loop or host mount configuration changed. Direct ZipFile/7z APFS reads then completed the 5s extraction. The complete iPhone 6 archive, kernel and DeviceTree are verified, but its separate userland cache was not fully extracted or inspected: the 5s GPU addresses and conclusion must not be presented as independent iPhone 6 userland proof.

## Carryover, effort and first gate

The selector/RTC recovery record, guarded boot-file staging, protected-region hashing, original A64 hardware routines and power sequencing remain useful. The 32-bit kernel bindings, IOSurface/H1ISP/AppleJPEG ABI, C++ object/vtable positions, storage completion callbacks, timer entry frames and native-module pointer layouts do not transfer unchanged. A 64-bit port needs original AArch64 initializer/exception code and new per-kernel service bindings, while APFS and SEP-mediated data protection introduce separate filesystem and key-provider contracts. Current accepted 7E18 work proves neither of them.

The nearby public XNU arm64 source is a substantial aid for pmap, boot arguments, exception frames, BSD/IOKit and timer structure. It does not supply a complete S5L8960X/T7000 platform, closed AGX stack, SEP service implementation or the precise binary addresses of 4903.272.5. A nearby public 4903 release must be treated as comparison evidence, not an exact source match.

Estimate for one experienced engineer: 4–8 weeks for a QEMU kernel/UART/MMU prototype if the register compatibility inventory closes; 2–4 additional months for storage/filesystem/launchd bindings; UI duration remains unbounded until the statically observed CPU compositor executes and the SEP feasibility gate closes. A clean stock-client-compatible SEP replacement, if permitted and feasible, is a substantial research project rather than an AES adapter tweak. These are planning estimates, not measured delivery promises.

First acceptance gate: an isolated QEMU boot with authentic 16H81 kernel logging through original UART adaptation, valid 4 KB page mappings, progressing architectural timer interrupts, and explicit failures for unsupported Apple CPU/MMIO/SEP operations. Do not advance to “launchd starts” or “SpringBoard visible” on fake-success SEP/GPU responses. Candidate C is the least prudent immediate native-PinePhone target until the SEP and UI gates are closed.
