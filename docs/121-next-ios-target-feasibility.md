# 121. Next iOS target: firmware feasibility study

7 October 2026; AHV-057. **Recommend B: iPhone 3GS (`iPhone2,1`), iOS 6.1.6 / 10B500. Rank B → A → C.** The 3GS combines an actual selectable CPU compositor, 4 KB AArch32 pages, pre-SEP key-store architecture and a 320×480 display contract. It is a research candidate, not a supported or booted profile. Fresh keybags and framebuffer/IOSurface integration remain hard acceptance gates.

This is an offline static study of the requested official archives. All firmware, container keys, extracted code, inspection copies and tool databases remain in ignored `work/next-ios-feasibility-20261007-001/`. Only original findings, hashes and documentation are tracked. No new-target port, boot, phone/UART access, profile/partition/PMIC change, signature/FairPlay bypass or Apple/carrier activation request was performed. 7E18 remains the primary profile and M68/N45 recovery remains protected.

## Ranking and decision gates

| Rank | Candidate inspected | Decision and principal uncertainty |
| --- | --- | --- |
| 1 | B: 3GS 6.1.6 / 10B500; iPhone 4 GSM 6.1.3 / 10B329 | Start with 3GS. Both preserve a selectable window-server CPU renderer and old-style platform drivers. Prefer the 3GS's display size and H2 camera to the iPhone 4's Retina/H3 contracts. Fresh class-key/keybag provisioning and real scanout must still work. |
| 2 | A: iPhone5,1/5,2 10.3.4 / 14G61 | Pre-SEP AArch32 avoids C's 64-bit/SEP project but introduces Swift CPU-specific registers, newer storage/security and render-server contracts. Selectable CPU compositor verified; fresh keybag and Swift CPU adaptation remain gates. |
| 3 | C: 5s iPhone6,1/6,2 and 6 iPhone7,2 12.5.7 / 16H81 | Actual A7 and A8 kernel granules are 4 KB. The 5s has a software-renderer fallback, but SEP-backed keybags need an endpoint that AES does not provide. A64 bootstrap/service ABI rewrite and APFS add further work. Defer as a separate research program. |

The iPhone 4 result covers the inspected GSM `iPhone3,1` archive, not uninspected iPhone3,2/3,3 variants. Both requested A board identities share the selected archive's root and kernel. C's kernel/DeviceTree/SEP analysis covers 5s and 6; detailed GPU userland analysis covers 5s, so the iPhone 6 compositor verdict is not independently established.

## 1. GPU / compositor

A software renderer used only for image snapshots would not meet this gate. The inspected path must be reachable from the window server's display update, with actual CPU drawing and a scanout handoff. Static control flow establishes candidate availability; it cannot establish working framebuffer surfaces, every UI effect or acceptable frame rate.

| Build | Exact selector and display-update fallback | Status |
| --- | --- | --- |
| B, both builds | `CA_ENABLE_OGL=0` in **backboardd**. `EAGLServer` constructor 0x32da6798 reads getenv/atoi; renderer 0x32da6964 returns null before requesting Display::eagl_context. `render_update` at 0x32da6a78 then reaches base `Server::render_update` at 0x32daf124 and `sw_renderer` at 0x32daf078, which creates `SWContext` and executes software rendering. | Actual branches and imports traced separately in both caches; original code hashes differ. No UI boot tested. |
| A | `CA_ENABLE_OGL=0` with Metal selection disabled or no `Display::metal_device`. Constructor 0x1dbcf688 caches the OGL flag; renderer 0x1dbcf828 skips GLES when false and returns null at 0x1dbcf916. Update 0x1dbcf98a takes the null branch to base update 0x1dcc2c4c and `sw_renderer` at 0x1dcc2b04, which installs `SWContext`. | No runtime boot tested. |
| C, 5s | EAGL renderer 0x18530bdac first calls `MTLCreateSystemDefaultDevice`; its **null-device** route plus cached getenv/atoi selection `CA_ENABLE_OGL=0` skips GLES. The resulting null renderer takes update 0x18530bbf0 through base update 0x185447e2c to `sw_renderer` at 0x185447f90 and a real `SWContext`. | Software path verified in 16H81. `CA_ENABLE_OGL=0` alone does not disable Metal. A nonnull device followed by failed Metal context is not proven safe. Device discovery must complete; no missing-GPU boot tested. |

C's once-only simulated-crash diagnostic is not an unconditional termination: the call reaches CrashReporterSupport's diagnostic routine and returns to the initialized software renderer. Do not infer fatality from its string. Conversely, do not infer working UI from finding SWContext symbols.

B's launch plist assigns `com.apple.CARenderServer` to backboardd. Our 7E18 SpringBoard EnvironmentVariables (`CA_ENABLE_MBX2D=0`, `CA_ENABLE_OGL=0`, `CA_AUTO_ENABLE_OGL=0`) therefore cannot simply be copied to SpringBoard in a newer profile. A also owns `com.apple.CARenderServer` through backboardd. A's `CA_ENABLE_METAL=0` preference/environment route exists, but a device-capability guard can override its disable flag; a null Metal device is the clear inspected fallback condition. For C, the backboardd/render-server owner and compositor client contracts must be respected too. All profiles would need target-specific IOMobileFramebuffer/IOSurface mappings and real completion/ownership behavior. DE2 scanout is reusable display hardware, not a PowerVR/AGX GPU implementation. These findings do not provide GLES/Metal acceleration to apps that explicitly require it.

## 2. Keybags and security hardware

**Our current AES service does not emulate fused UID/GID keys or a modern key store.** `pinephone-xnu-crypto/aes.c` rejects every nonzero key selector before touching buffers; `service.c` asserts 32-bit pointers. It supplies explicit-key CBC, not a substitute for SEP or evidence of 6/10 class-key compatibility. [The accepted AES work](48-pinephone-native-software-aes.md) makes the same limitation explicit.

B's AppleKeyStore attaches through IOResources and depends on AppleEffaceableStorage, IOCryptoAcceleratorFamily and AppleMobileFileIntegrity; no SEP provider is present. A's AppleKeyStore also attaches through IOResources and links IOCryptoAcceleratorFamily, AppleEffaceableStorage, AppleCredentialManager and AMFI; there is no SEP dependency in the selected firmware. A/B therefore remain plausible for an original software provider backed by fresh, project-owned synthetic device keys, but **not proven**. Matching IOAES operations, random/key derivation, wrapping, class-key persistence and lock/unlock error semantics is new work. Success cannot be supplied for unavailable device-key operations. Synthetic keys do not unlock data or keybags from real iPhones.

C's AppleSEPKeyStore publishes AppleKeyStore/AppleKeyStoreUserClient and depends on AppleSEPManager and slave-processor services. Its actual null-endpoint branch reaches an assertion path before the `no-effaceable-storage` property on `IODeviceTree:/defaults` chooses a fake wrapping key. On A7 this is endpoint load 0xfffffff008420e60, assertion branch 0xfffffff008420e68; A8's equivalent starts 0xfffffff0084818d8. That option substitutes an effaceable-storage input after an endpoint exists; it does not replace SEP IPC. Keybag creation keeps real error/retry semantics. Missing SEP therefore breaks the stock keybag/credential/biometric service contract. The exact earliest boot failure and whether an unencrypted root reaches launchd without it remain untested; root mounting is not keybag acceptance. [Apple's SEP description](https://support.apple.com/guide/security/the-secure-enclave-sec59b0b31ff/web) supplies architectural context; these specific dependency/branch claims come from 16H81 itself.

First keybag acceptance on A/B: stock clients create a **fresh** synthetic private-data keybag, exercise real class-key encryption/unwrapping, lock/unlock with correct access denial, write/read an encrypted test file, and recover the same file after reboot. Keep signing/entitlement checks active. On C, first establish an honest compatible key-store/endpoint contract; substituting AES and claiming SEP success is not a viable test.

The local activation exception in AGENTS.md covers 4A102/7E18 only. Setup-screen visibility is a valid early UI goal for these candidates. Home-screen readiness is an additional unresolved offline gate; this study does not extend activation scope or contact services.

## 3. CPU/MMU and platform ABI

| Target | Actual kernel/page evidence | Platform contracts and early compatibility work |
| --- | --- | --- |
| B — 3GS/4 | Both banners xnu-2107.7.55.2.2; `_page_size` at 0x802d4564 = 4096 and `_page_shift` at 0x802d456c = 12. | 32-bit ARMv7 platform; PL192 VIC/Samsung UART families remain. Target-specific thread, exception, timer, interrupt and serial bindings remain required. Startup touches ACTLR and implementation-specific p15/opc1=1/c9/c0/opc2=2; c15 cache-diagnostic operations also occur in scanned code, with reachability not established. The time helper dispatches a callback at timer-state + 0x84 through TPIDRPRW; serial dispatch uses TX-ready/TX-char slots +8/+12. |
| A — iPhone 5 | xnu-3789.70.16~21 / RELEASE_ARM_S5L8950X; actual hardware-page-size constant at 0x8037de98 = 4096. | Apple Swift ARMv7s. Entry 0x80007084 immediately reaches Apple CP15 c15 tuning accesses; AIC v1 at 0x3f200000, Samsung v1 boot UART6 at 0x32b00000/IRQ27. Absolute-time routine reaches MRRC p15 c14 and physical-timer CP15 operations. |
| C — 5s/6 | Both xnu-4903.272.5~1; actual TCR immediates 0x00000022a51a251a and 0x00000022a51b251a. TG0 = 00 and TG1 = 10 select 4 KB. Startup increments tables by 0x1000 with 512 entries / 2 MiB blocks. Independent verification rehashed both kernels and decoded all immediate chunks. | AIC v1/AppleInterruptController, Samsung UART and architected CNTPCT/CNTP_TVAL/CNTP_CTL accesses; Apple S3_*_C15_* and ACTLR families still need semantics/compatibility handling. 64-bit boot arguments and exception frames are new. |

All inspected page configurations clear the 4 KB gate. [Arm's A53 manual](https://documentation-service.arm.com/static/6040c321ee937942ba301626), ID_AA64MMFR0 table, confirms missing 16 KB support. Decode C's different TG0/TG1 encodings using [Arm's official TF-A definitions](https://raw.githubusercontent.com/ARM-software/arm-trusted-firmware/v2.11.0/include/arch/aarch64/arch.h) and [Apple's nearby public proc_reg.h](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-4903.270.47/osfmk/arm64/proc_reg.h), rather than conflating VM page constants, Mach-O alignment and hardware translation granules.

A53 EL2 trapping is selective: HCR TACR covers ACTLR; TIDCP covers specified AArch32 c9–c11 encodings and the AArch64 implementation-defined control space. It is not a blanket AArch32 c15 trap or a universal UNDEFINED-instruction handler. A's c15 instructions appear before normal kernel initialization. Each reached operation needs documented native substitution or a verified trap/emulation path; no unexplained fault may be ignored. CPU-ID/cache/TLB/timer controls have separate rules. The instruction inventories are static executable scans with bounded function checks, not proof of runtime reachability or complete architectural conformance.

C's actual corecrypto also contains AESE/AESMC/AESD/AESIMC. Check the board's crypto-extension feature ID and selected code path before relying on those instructions; the study performs no new hardware probe. A53-compatible 4 KB pages alone do not prove ISA, MMU, interrupt or peripheral equivalence.

## 4. Reuse and 64-bit changes

Hardware algorithms are reusable; exact-build ABI bindings are not. The primary development profile remains 7E18. This study does not select a new kernel in the native binding registry or replace any accepted profile.

| Component | Reusable original work | Rebinding or new work on A/B | Additional changes on C |
| --- | --- | --- | --- |
| Storage | A64 MMC2 transport, masked clock/GPIO ownership, bounded reset, DMA/cache maintenance, COW and drained recovery | Discover target IOStorageFamily/block-device/descriptor contracts, target filesystem and data-protection provisioning; keep fresh synthetic data separate | 64-bit descriptors, DMA/pointer conversion and APFS container/volume setup; existing HFS tools are not APFS validators |
| Display | Panel, DE2/TCON/DSI scanout, backlight and ownership/adoption policies | Target framebuffer/IOSurface contracts, render-server connection, logical dimensions and measured CPU compositor | New 64-bit IOKit/IOSurface userspace boundary; A7/A8 GPU APIs are not supplied by the A64 display engine |
| Touch/buttons | GT917S, TWI0, coordinate transform, Home/Power/volume hardware | Target IOHID digitizer/event classes and event-routing ownership; preserve caller/build guards | AAPCS64 entry and 64-bit event objects; stock backboardd integration |
| Camera | OV5640/CSI, DMA ring/queue ownership, exposure/orientation, software JPEG and verified rail adoption | New camera/AVFoundation/IOSurface/FigRecorder contract for each target; no assumption that H1ISP carries unchanged | 64-bit surface, buffer ownership and userclient contracts; no reuse of 32-bit vtable addresses |
| Battery/power | AXP803 RSB acquisition, ADC/status, charging and bounded clean final halt/reset | Target IO(PM)PowerSource publication, properties and shutdown hooks | 64-bit service layout and EL2 entry; watchdog remains trial-only plus drained-restart fallback |
| USB | MUSB FIFO/async-request foundation and clock-lease ownership | The current 7E18 XNU USB stack has not enumerated: target IOUSBDeviceFamily/controller/Mux ABI still needs work | 64-bit controller ABI and stock composite descriptors; pairing is a later real-device test |
| Selector/recovery | AHVBOOT/eMMC router, SD override, Jumpdrive, RTC trial selection, rollback/hash checks | OS-independent foundation; add a new trial only after a separately reviewed candidate and isolated storage plan | Linux/AArch64 Image wrapper reusable, but it is not a 64-bit XNU initializer |

Existing bindings independently prove the cost of even a 32-bit transition: 4A102 obtains CPU data through r9 plus offset 0x2a0; 7E18 uses TPIDRPRW plus offset 0x338. The original AES service requires sizeof(uintptr_t) == 4, and fused-key requests reject before buffer access. None of those constants establish an ABI for 6/10/12.

A 64-bit route needs an AArch64 XNU boot-argument/device-tree initializer, new exception and thread-context veneers, TTBR/TCR/MAIR translation setup, correct cache/TLB and atomic semantics, 64-bit object/vtable/IOUserClient layouts, original syscall/interrupt/timer/UART bridges and separately verified DMA address conversion. Port the hardware algorithms with explicit wire widths; do not widen every uint32_t because registers and pixel/JPEG formats retain their own widths.

Public Apple [XNU 4903.270.47](https://github.com/apple-oss-distributions/xnu/tree/xnu-4903.270.47) includes arm64/start.s, arm64/locore.s, arm64/machine_routines.c, arm64/proc_reg.h and arm/pmap.c. It explains exception, translation, thread and Cyclone/Typhoon-specific CPU control paths and makes an original arm64 adaptation less opaque. It is not the actual 4903.272.5 binary build, does not provide a complete PinePhone BSP, and does not replace proprietary SEP/key-store/GPU/camera drivers. Its configurable page-size macros alone do not prove the granule of a shipped device kernel; this study uses actual TCR immediates for C.

The inspected [iOS 10 public 3789.70.16 osfmk tree](https://github.com/apple-oss-distributions/xnu/tree/xnu-3789.70.16/osfmk) and the nearby [iOS 6-era 2050.48.11 tree](https://github.com/apple-oss-distributions/xnu/tree/xnu-2050.48.11) omit their ARM directories. Generic XNU/IOKit source helps those ports, but those source releases do not supply the missing device-specific machine implementation.

**Capacity is a separate gate.** The 3GS restore HFSX root is 1,420,832,768 bytes; iPhone 4 is 1,271,173,120 bytes, before private data. A's restore contains an HFS volume of 2,917,838,848 bytes and an hfs root/data fstab despite also shipping APFS 0.3. C 5s's actual restore is APFS with a 5,384,499,200-byte physical window. None is a drop-in fit for the accepted 7E18 1 GiB root+data window. Review a new isolated region and rollback before any later physical installation; never reuse or grow the accepted M68/7E18 windows in this study.

## 5. Effort and acceptance order

These are planning estimates for one experienced development stream, not measured schedules. They assume the CPU, fresh-keybag and scanout gates pass. They exclude Apple services, GPU-app acceleration, commercial polish and hardware features that are still unaccepted on 7E18. A failed gate can invalidate the estimate rather than merely add a few weeks.

| Candidate | Kernel UART / timer in QEMU | Stock launchd and local storage | CPU-composited setup UI | Accepted 7E18 hardware parity |
| --- | --- | --- | --- | --- |
| B — 3GS | 2–4 engineer-weeks | 5–10 weeks cumulative, including fresh keybag test | 9–18 weeks cumulative | 17–34 weeks cumulative; iPhone 4 adds roughly 6–14 weeks |
| A — iPhone 5 | 2–5 weeks | 6–12 weeks cumulative | 16–32 weeks cumulative | Not separately bounded by this study; modern camera/queue contracts follow the UI gate |
| C — 5s | 4–8 weeks | A further 2–4 months for storage/filesystem/launchd adaptation, conditional on security-service admission | No defensible bound until the SEP contract closes and the observed CPU fallback executes | Separate research project; no credible complete-port schedule yet |

Recommended next implementation gate, **after a separate porting instruction**: an isolated 10B500 QEMU run prints its authentic kernel banner through original UART adaptation, maintains timer/scheduler progress, and drains/resets cleanly. Before that, original synthetic probes must classify the reached privileged operations and exception behavior. Kernel progress precedes stock launchd; fresh-keybag persistence precedes UI acceptance; a stock CPU-composited setup frame precedes physical touch/Camera trials. The existing iPod software reference stays available.

For B, the first UI gate is unmodified backboardd delivering actual CPU-composited Setup/SpringBoard pixels through a new truthful IOSurface/framebuffer provider, with OGL disabled in the correct process. Do not accept an Apple logo, a CPU rasterizer symbol, a snapshot-only renderer or synthetic success from an unsupported GPU/security request. Later hardware acceptance repeats preview → shutter → Photos → reboot/persistence and clean Power-slider halt, with continuous UART, owner wait and protected recovery.

## Inputs and reproducibility

| Official archive | Bytes | SHA-256 |
| --- | ---: | --- |
| [B: 3GS 6.1.6 / 10B500](https://secure-appldnld.apple.com/iOS6.1/091-3457.20140221.Btt3e/iPhone2,1_6.1.6_10B500_Restore.ipsw) | 822,970,962 | `37a4b3bb0cbc0cc4c94f4ec2987f23c9207644c2669084084c4a78e8325e6b91` |
| [B: iPhone 4 GSM 6.1.3 / 10B329](https://secure-appldnld.apple.com/iOS6.1/091-2610.20130319.Bedr4/iPhone3,1_6.1.3_10B329_Restore.ipsw) | 938,891,219 | `6bcce44ca93851cecfc87e932f6272ff84bf73b9bab0c2f0c8aeb30eedfda6fa` |
| [A: iPhone 5 10.3.4 / 14G61](https://updates.cdn-apple.com/2019/ios/091-25277-20190722-0C1B94DE-992C-11E9-A2EE-E2C9A77C2E40/iPhone_4.0_32bit_10.3.4_14G61_Restore.ipsw) | 2,000,796,302 | `31b4e67cdeae511bd27ff8a2a285753f7ac9608b8d848e1dec68efc980108695` |
| [C: iPhone 5s 12.5.7 / 16H81](https://updates.cdn-apple.com/2023FCSWinter/fullrestores/032-14411/390C166E-349A-452E-ADFE-0CF3895F6070/iPhone_4.0_64bit_12.5.7_16H81_Restore.ipsw) | 3,014,914,207 | `294f0eb47b5d9692e46039484be27638869647596e3101edbcb7281eb3f883c2` |
| [C: iPhone 6 12.5.7 / 16H81](https://updates.cdn-apple.com/2023FCSWinter/fullrestores/032-14159/3DCCA12B-087F-438C-B69D-B6316C46910F/iPhone_4.7_12.5.7_16H81_Restore.ipsw) | 3,031,150,892 | `7c10ff0e4cdbe24f33012e47e8458a8ae8c858f2e3dbfce766c196f5d229cadb` |

Firmware identity comes from the archived BuildManifest, actual kernel banners, parsed trees/prelinked personalities and cache instruction paths. Catalog checksums are cross-checks, not independent validation of Apple's firmware signatures. Whole-file archive hashes, component hashes, original cache/code-section hashes, decoder checks and tool provenance are preserved privately. Reconstruction of inspection file offsets or decoded slide pointers changes an analysis copy only; it is not an execution patch. No Apple instructions or keys are reproduced in tracked artifacts.

The [A inspection](drafts/next-ios-A-feasibility.md), [B inspection](drafts/next-ios-B-feasibility.md) and [C inspection](drafts/next-ios-C-feasibility.md) give the branch addresses, symbols, component hashes and private receipt names. [The compact validation record](../validation/next-ios-target-feasibility-2026-10-07.json) states proof scope and unresolved gates explicitly. The private study-root receipt `shared/independent-c-page-check.json` independently verifies both C kernel hashes and reconstructs the complete TCR immediate from its four move-immediate chunks.

Executed: official archive downloads, whole-file hashing, offline container decoding/decompression and validation, focused filesystem extraction, Mach-O/DeviceTree/prelink/cache parsing, bounded static instruction inspection, and the existing repository checks. `make test` passes **65 CTests and 700 Python tests with no skips** using the existing ignored Unicorn dependency; no new-target build or boot is part of that suite. Final repository audit and whitespace checks pass. No phone run, new-target QEMU boot, keybag creation, camera test, profile promotion or storage write was executed. Firmware, keys, Apple code, tools and private inspection scripts remain ignored; this study commits original documentation and metadata only.
