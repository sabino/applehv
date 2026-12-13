# Candidate B: iOS 6.1.x on iPhone 3GS and iPhone 4

Inspection date: 7 October 2026. This is a read-only feasibility study, not a port or a boot result. Original Apple archives, public container keys, extracted binaries, disassembly and receipts remain in ignored `work/next-ios-feasibility-20261007-001/B/`. No phone, UART, profiles, automount, partitions or Apple activation services were accessed. No Apple code was modified for execution; reconstructed Mach-O files only rebuild inspection file offsets while retaining loaded virtual addresses. The existing activation exception covers 4A102/7E18, not these builds.

**Prefer iPhone2,1 / 6.1.6 / 10B500 within B.** Both firmwares retain a selectable CPU compositor, and both use 4 KiB pages with no SEP. The 3GS offers the smaller 320×480 UI and the nearer H2 camera/display generation. However, a new AppleKeyStore/data-protection adapter and a new IOMobileFramebuffer/IOSurface scanout contract are unresolved gates. CPU rendering is established statically; a usable setup screen is not.

## Preserved original inputs

The archives were downloaded directly from Apple's HTTPS archive endpoints; complete file sizes and SHA-256 matched the independently retrieved catalog metadata. That establishes byte identity to the catalog and transport origin, not independent cryptographic verification of every firmware signature.

| Input | Bytes | SHA-256 |
| --- | ---: | --- |
| [iPhone2,1 6.1.6 10B500](https://secure-appldnld.apple.com/iOS6.1/091-3457.20140221.Btt3e/iPhone2,1_6.1.6_10B500_Restore.ipsw) | 822,970,962 | `37a4b3bb0cbc0cc4c94f4ec2987f23c9207644c2669084084c4a78e8325e6b91` |
| [iPhone3,1 6.1.3 10B329](https://secure-appldnld.apple.com/iOS6.1/091-2610.20130319.Bedr4/iPhone3,1_6.1.3_10B329_Restore.ipsw) | 938,891,219 | `6bcce44ca93851cecfc87e932f6272ff84bf73b9bab0c2f0c8aeb30eedfda6fa` |

Actual BuildManifest/Restore metadata confirms `n88ap`/`iPhone2,1`/10B500 and `n90ap`/`iPhone3,1`/10B329. IMG3 container decryption uses published keys only; independent LZSS decoding verifies declared lengths and Adler-32. Both actual kernel banners identify Darwin 13.0.0, `xnu-2107.7.55.2.2`; their RELEASE suffixes identify S5L8920X and S5L8930X respectively.

| Inspected component | 3GS SHA-256 | iPhone 4 SHA-256 |
| --- | --- | --- |
| Decompressed kernel | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` | `82127c1ea84dbc1b55f423a4d60cdfe6a3baaabc117d4a891af0b502e57a2c47` |
| Decrypted DeviceTree | `6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad` | `8ac9327478b8c47baafd345869d062a142cc5476cedca08471e459b7f471f48f` |
| Original dyld cache | `ec8de93c20b9a3233070a78d7ce9e51b57c43467a94a6bbf03b569446f4d6476` | `51a73fb0d39f2d7689641a1572f7895105902f5dd1792c2fc9d96eb6d74506dc` |
| Original QuartzCore `__TEXT` segment | `533b261165d80127824299f80de2baa4a96cd413cdfcc6368a2001facd30014e` | `fadf5836210ae7c3a259c9f6696885ec40fe9e603bd0e212056e40069cbc538d` |
| Original QuartzCore `__text` code section | `ade1e2229730585ae9d1577eb79ed17048d07453c6a1298831df0d32dbe1bf05` | `41c7c4a6f7e2be8c839890ad33d1d25038991cffefac702382a83933997427d8` |

The two QuartzCore libraries are **not byte-identical**. Their code is inspected independently and has the same selector/fallback flow at the VAs below. Local symbol names were recovered from each cache's own local-symbol region, not assumed from another firmware. The separate reconstructed inspection-copy hashes are `2b408dda32b0356385209b1620cbb664958e2b4483af34386261934faaaab4c0` and `f95f4964829398d42b4c41a35ae8768b60321b5106e45b1639c875c67b0a82dc`; these include repaired headers and shared link-edit content and must not be presented as original-library hashes.

## GPU gate: selectable CPU compositing exists

**Firmware-confirmed:** QuartzCore's `CA::WindowServer::EAGLServer` constructor at `0x32da6798` initializes a once-only `enable_ogl` flag from `CA_ENABLE_OGL`. The string is at `0x32dddc22`; indirect-symbol tables identify calls through `0x32dd6f34` as `getenv` and `0x32dd6c74` as `atoi`. An absent variable defaults to enabled; a present value with numeric result zero disables OGL. The flag's address is `0x396c5cfc` in 10B500 and `0x3970ecfc` in 10B329.

The exact route in both builds is:

1. `EAGLServer::renderer()` at `0x32da6964` checks this flag before calling `Display::eagl_context()`. When disabled it returns a null GLES renderer.
2. `EAGLServer::render_update()` at `0x32da6a78` takes its null branch at `0x32da6ac0` and tail-calls `Server::render_update()` at `0x32daf124`.
3. The latter calls `Server::sw_renderer()` at `0x32daf078`, constructs a context and installs the genuine `CA::OGL::SWContext` vtable, then uses the common `render_display` routine with that software context.
4. `EAGLServer::render_surface()` at `0x32da6a10` similarly falls back to `Server::render_surface()` at `0x32daf0d8`. Its CPU implementation includes real software texture/surface/shape methods; this is more than a surviving diagnostic string.

The `OGL` C++ namespace includes both GLES and SW implementations. Its presence does not imply that the selected SWContext calls the PowerVR driver. Both prelinked kernels nevertheless contain `com.apple.IMGSGX535`, which stock defaults can use.

**Process selection matters:** the actual launch plists show `/usr/libexec/backboardd`, running as `mobile`, owns `com.apple.CARenderServer`, `com.apple.iohideventsystem` and the display services. SpringBoard is a separate process. A later adapter must select `CA_ENABLE_OGL=0` in **backboardd's environment**, before its renderer initialization. Setting only SpringBoard's environment as in 7E18 is insufficient. No profile/environment was changed in this study.

**Unresolved scanout gate:** the CPU path still requires a working `IOMFBDisplay`, IOSurface ownership/locking, surface queues and frame presentation. 10B500 has `AppleM2DisplayDrivers` 116.0 / AppleM2CLCD, IOSurface 52.5.17; 10B329 has AppleCLCD 93.0.9 plus AppleDisplayPipe 97.0.2, with IOSurface 52.5.17. The kernel/user-client methods and queue ABI require new measured bindings. Software composition does not supply the framebuffer service and does not make GLES apps render without a GLES driver. First acceptance: unmodified backboardd submits a CPU-composited setup-screen frame through the original PinePhone scanout provider, with stock signing checks active.

## Security hardware and data protection

**Firmware-confirmed:** neither BuildManifest contains SEP firmware/components, and neither prelinked kernel has a SEP service. The AppleKeyStore personality is an IOResources service, with AppleEffaceableStorage, IOCryptoAcceleratorFamily and AppleMobileFileIntegrity dependencies. There are 135 prelinked entries in 10B500 and 160 in 10B329. The kernels also contain EncryptedBlockStorage and IOFlashStorage, so absence of a SEP does not mean absence of encrypted storage/keybag requirements.

AppleKeyStore is at `0x80afa000` (10B500, 53,248 bytes, SHA-256 `749f42132537d5f97c81983a98f210f3f0ef742aa2543ae0d295bd884ee1fe50`) and `0x80aff000` (10B329, 53,248 bytes). Actual diagnostic strings identify `IOAESAccelerator`, UIDPlus availability, device-keybag access on secure root, effaceable-key readback and keybag creation failure/retries. These are **dependency clues**, not proof that a synthetic key is accepted.

**Correction to the premise:** our accepted software AES provider supports explicit-key CBC and rejects every nonzero UID/GID selector. It does not currently emulate a synthetic fused device key; [Chapter 48](../48-pinephone-native-software-aes.md) explains the non-prefix root-handshake route. A newer AppleKeyStore adapter must therefore implement and test additional contracts rather than inherit a claimed working keybag implementation.

**Inference, conditional:** software-only handling of fresh, project-owned data is architecturally more plausible here than on a SEP-dependent target. It would need a stable private synthetic device key, real key derivation/wrapping, original IOAESAccelerator/crypto-service completion semantics, persistent effaceable-storage behavior and correct lock/unlock state transitions. Synthetic keys cannot decrypt another device's existing UID-bound data and do not provide Apple's hardware security properties. Apple's [2014 security guide](https://www.apple.com/hk/privacy/docs/iOS_Security_Guide_Oct_2014.pdf) describes the UID-bound design; it is an explanatory primary source, not a substitute for these two binaries.

**Unresolved acceptance:** create a fresh private keybag/data volume using stock services, create protected data, drain and reboot, read it back, then test lock/unlock and failure behavior without pretending an unavailable selector succeeded. Do not disable AMFI, signatures, sandboxing, FairPlay or lock checks to pass this gate. No keybag operation or activation experiment ran here; the 4A102/7E18 local-activation permission is not extended implicitly.

## CPU, MMU and platform ABI

**Firmware-confirmed:** both kernels are 32-bit ARM Mach-O images; `_page_size` at `0x802d4564` contains 4096, and `_page_shift` at `0x802d456c` contains 12. Both entry PCs are `0x80086084`. Their startup code writes TTBR0, TTBR1 and TTBCR using AArch32 CP15; this is the existing 4 KiB/32-bit adaptation class, not a 64-bit port or a 16 KiB granule requirement.

Startup at `0x80086348` reads and later writes `p15, opc1=1, c9, c0, opc2=2`, then modifies ACTLR (`p15,0,c1,c0,1`). Treat the implementation-specific bit meanings as CPU-specific; copying those values to A53 is not a verified cache policy. Kernel code also contains c15 cache-diagnostic accesses, for example `p15,0,c15,c2,6` at `0x8007c664` and `p15,0,c15,c0,0` at `0x8007c668`; their presence is not proof that ordinary boot executes them. Linear-disassembly inventory also contains literal-pool false positives, which must not be promoted to executed instruction requirements.

**Architectural inference:** EL2 can control ACTLR trapping with HCR.TACR. HCR.TIDCP covers defined AArch32 implementation-defined CP15 c9/c10/c11 spaces; it is not a blanket interceptor for arbitrary c15 instructions. An unsupported c15 encoding may instead fault in EL1. The current native route's undefined-instruction adaptation and exact instruction guards therefore remain relevant; an EL2 design cannot promise to trap every Apple-specific access. The [Cortex-A53 TRM](https://documentation-service.arm.com/static/6040c321ee937942ba301626) is the primary reference for the trap/register distinction. No CPU experiment ran.

The actual trees retain PL192 VIC at physical `0x38e00000`: three VIC banks on 3GS, four on iPhone 4, 64 KiB stride. UART0 is `uart-1,samsung` at `0x38000000`, size 4 KiB, IRQ24 on 3GS and IRQ22 on iPhone 4. These are not PinePhone GIC/16550 ABIs. Firmware serial code uses a callback table for TX-ready, TX-char, RX-ready and RX-char; at `0x8027c328` it checks the ready callback at table +8 and sends the character through +12. Original A64 UART/GIC hardware code can be reused behind newly measured bindings.

`mach_absolute_time` at `0x8008b350` resolves through a veneer to the ARM helper at `0x80089444`; it reads the per-CPU structure through TPIDRPRW and dispatches a time callback at +0x84 of the timer state. `_PE_call_timebase_callback` at `0x8027bc50` retains a rational timebase callback. This establishes the callback style, not a complete timer/IRQ binding. A64 generic-timer counters, deadline programming, IRQ arguments and scheduler progress need fresh exact-build adapters and executed tests.

The nearby public [XNU 2050.48.11 tree](https://github.com/apple-oss-distributions/xnu/tree/xnu-2050.48.11), pinned tree SHA `4abd0e5909cf9dd063df2323306c1f1dffb2a536`, has no ARM/ARM64 files. It helps with shared BSD/IOKit definitions but does not supply this firmware's ARM pmap/entry implementation; actual banners are XNU2107.7.55.2.2, not that public version.

## What carries over

| Component | Reusable original work | New build-specific work |
| --- | --- | --- |
| Storage | A64 MMC2/PMIC admission, block I/O, DMA ownership, drain, isolation and HFS checks | IOKit metaclass/vtable/callback bindings; EncryptedBlockStorage/keybag admission; larger separate root/data layout |
| Display | Panel/DE2/TCON, CPU scanout, orientation and presentation instrumentation | IOMobileFramebuffer/IOSurface queue and user-client contracts; backboardd renderer environment |
| Touch/buttons | GT917S and GPIO/TWI transactions, normalized samples | IOHIDFamily 1.8.0/AppleMultitouchSPI 243.2 event ABI and backboardd consumer; Home/Power/screenshot semantics |
| Camera | OV5640/CSI/DMA ownership, orientation/exposure and kernel JPEG | Stock H2 7.36.0 on 3GS or H3 9.44.0 on iPhone 4; new FigRecorder/IOSurface contracts. AppleJPEGDriver 3.0.22 is present in both |
| Battery/shutdown | AXP803 RSB reads, charger admission, bounded drain/halt and WDOG recovery | D1755/D1815 power-source consumers and exact stock shutdown/restart bindings |
| USB | Original MUSB clock lease/controller lifecycle and test contracts | IOUSBDeviceFamily 2.0.0 / AppleUSBDeviceMux ABI; current 7E18 enumeration itself remains unfinished |
| Selector/recovery | eMMC router, SD override, RTC recovery, early-trial WDOG and protected readbacks | Separate guarded profile, new hashes/bindings and approved reserved region; no accepted-window reuse |

**Capacity gate:** actual root HFSX windows are **1,420,832,768 bytes** on 3GS and **1,271,173,120 bytes** on iPhone 4, before a private data volume. Neither fits the accepted 1 GiB 7E18 logical region. Later installation requires a separate, reviewed larger region and rollback; do not resize/reuse the accepted M68/7E18 windows or infer unused eMMC space is unreserved.

## Effort, milestones and stop conditions

Estimates are engineering judgment for one experienced owner/agent development stream, using existing hardware code and original adapters. They are not measured schedules and exclude App Store, Apple services, GLES acceleration, modem/audio/Wi-Fi feature expansion and any bypass.

| Milestone | 3GS planning range | iPhone 4 increment | First acceptance / stop condition |
| --- | --- | --- | --- |
| AArch32 kernel entry/UART/timer in QEMU | 2–4 weeks | 0–2 weeks | Stock kernel prints its actual banner, timer advances and resets cleanly; classify every implementation-register fault before proceeding |
| Read-only root, private fresh data, launchd and keybag | 3–6 further weeks | 1–2 weeks | Unmodified PID1 starts; stock keybag operations persist and fail correctly. Stop UI work if this requires security-check suppression |
| CPU-composited setup UI and touch | 4–8 further weeks | 2–4 weeks | Backboardd selected with CA_ENABLE_OGL=0, real CPU frames and native touch; no SGX emulation or signing failure concealed |
| Camera, battery/buttons, persistent photo and clean recovery parity | 8–16 further weeks | 3–6 weeks | Manual preview/shutter/Photos/reboot, battery and full halt, with continuous UART and protected recovery |

Total planning envelope: roughly **17–34 engineer-weeks for 3GS**, or **23–48 for iPhone 4**, if the keybag and scanout gates pass. Failed gates can invalidate those ranges; a kernel UART result is not a UI feasibility pass. Recommend 3GS first within B, with iPhone 4 as the second binding target rather than parallel port development.

## Private receipts and executed limits

`*-download-report.json`, `firmware-components-confirmation.json`, per-device `decode-report.json`, `page-size-confirmation.json`, `kexts.json`, `prelink-metadata2.json`, `devicetree.json`, `quartz-provenance2.json`, `QuartzCore-locals.json`, `quartz-stub-confirmation.json`, `quartz-focused-disasm.txt` and `quartz-fallback-disasm.txt` make the static claims reproducible from preserved originals. All Apple bytes and keys stay ignored. Decoder/extractor failures are retained: the old 4 KiB-only FileVault assumption rejected the actual 512-byte transport blocks; a new output decoded them correctly; the modern ipsw extractor does not support these legacy cache/kext formats, so bounded original read-only parsers were used.

Executed: downloads, whole-file hashes, container decryption/decompression checks, targeted HFS extraction, independent Mach-O/data-tree/prelink parsing and focused disassembly. Not executed: QEMU boot, native builds, phone trial, keybag creation, signature/FairPlay bypass, activation, hardware writes, Apple/carrier-service contact or production promotion.
