# Candidate A: iPhone 5 iOS 10.3.4 / 14G61 feasibility

Study: 7 October 2026. Static inspection only; no port, guest execution, phone
access, staging, activation, signature changes or FairPlay work. Original
archives, extracted resources and disassembly stay in ignored
`work/next-ios-feasibility-20261007-001/A/`. This draft contains original analysis,
addresses, interfaces and provenance, without Apple code or keys.

The software-compositor gate is positive at the control-flow level. The largest
new blockers are Swift-specific privileged instructions very early in startup,
modern data-protection services and the changed display/input/server contracts.
A6's absence of SEP removes one hardware dependency; it does not make the
existing 7E18 AES provider sufficient. Recommend A after the older iOS 6 route,
subject to isolated CPU and keybag acceptance gates.

## Inputs actually inspected

The archive is the [official Apple CDN iPhone 5 restore archive](https://updates.cdn-apple.com/2019/ios/091-25277-20190722-0C1B94DE-992C-11E9-A2EE-E2C9A77C2E40/iPhone_4.0_32bit_10.3.4_14G61_Restore.ipsw).
It is 2,000,796,302 bytes; verified whole-file SHA-256 is
`31b4e67cdeae511bd27ff8a2a285753f7ac9608b8d848e1dec68efc980108695`.
The build manifest selects the **same** `kernelcache.release.iphone5` and
`058-74968-065.dmg` for N41AP and N42AP. No separate GSM/global kernel port is
indicated by these identities. The archive also contains N48/N49 5c identities;
those are not accepted targets by this study.

The unencrypted IMG3 kernel DATA uses `complzss`; its declared size and Adler-32
match the independent decoder. The original compressed kernel and both device
trees remain preserved. Decompressed kernel is 20,566,016 bytes with SHA-256
`bbc90ec2bd9ce1cc43c6a98b47d39348d63443b5d6c22293f23a1f43bebe4b46`.
No container key was needed for the inspected kernel, device tree or root DMG.

The actual restore root DMG contains **HFS**, not an assumed APFS image;
7-Zip reports 2,917,838,848 decoded bytes. Stock `/private/etc/fstab` specifies
`disk0s1 / hfs ro` and `disk0s2 /private/var hfs rw,nosuid,nodev`.
The kernel includes `com.apple.filesystems.apfs` 0.3. This establishes APFS
availability, not that this preserved restore root or a future private data
volume must use it. Migration policy and actual future mounts still require
runtime evidence. The ARMv7s shared cache is 705,200,128 bytes, SHA-256
`99f57aad4f2d19eaa295afc844b5462df4fc0ce4ae09278db429254bd176fb94`.

Receipts: `archive-hash.json`, `archive-report.json`, `kernel-decode.json`,
`artifacts-sha256.json`, `root-dmg-catalog.slt`, `selected-prelink.json`,
`dtree-n41.json`, and `findings.json` beneath the ignored A directory.

## GPU: stock server fallback is present

The stock launch plist gives **backboardd**, not SpringBoard, the
`com.apple.CARenderServer` Mach service. Configure a future isolated server
process's environment; copying the old SpringBoard-only environment is not
sufficient. No configuration or firmware file was changed in this study.

The actual QuartzCore local symbols and Thumb control flow provide this chain:

| Mechanism | Actual unslid address and observation |
| --- | --- |
| `CA::WindowServer::EAGLServer` constructor | `0x1dbcf688`; first initialization reads `CA_ENABLE_OGL` (`0x1dd18d23`) through `_getenv`, default true; non-null result passes through `_atoi`, cached as boolean at `0x3862b219` |
| `_getenv` / `_atoi` stubs | `0x1dd0d2b4` / `0x1dd0ceb4`; names verified against the cache's indirect symbol table |
| Hardware renderer choice | `EAGLServer::renderer`, `0x1dbcf828`, first considers Metal; absent display Metal device skips that creation path |
| Disable GLES | `0x1dbcf89e` branches around `Display::eagl_context` and GLES allocation when the cached OGL enable byte is zero |
| Null hardware renderer | Returns zero at `0x1dbcf916` |
| Live display update fallback | `EAGLServer::render_update`, `0x1dbcf98a`; null branch at `0x1dbcf9a2` reaches `0x1dbcf9f4`, then tail-calls base `Server::render_update`, `0x1dcc2c4c` |
| Software rasterizer | Base update calls `Server::sw_renderer`, `0x1dcc2b04`; it allocates 20,000 bytes and installs the `SWContext` vtable, then renders the display |
| Surface rendering | `EAGLServer::render_surface` has the analogous null fallback to base `Server::render_surface`, `0x1dcc2bee`, which also calls `sw_renderer` |

This is a server display-update route, not merely a CARenderer offscreen API
or a software-related string. The `CA::OGL` namespace also contains CPU
`SWContext`; its name alone does not imply GLES execution.

Metal needs a precise qualification. `CAMetalContextIsEnabled` at
`0x1dcf9bfe` reads EnableMetal/DisableMetal preferences and
`CA_ENABLE_METAL` through getenv/atoi. A zero environment value selects a
cached disabled state. A subsequent `CADeviceUseB3A8` capability result can
override that state before the function returns. Consequently the static
safe route is **no usable display Metal device plus OGL disabled**; the study
does not assume every failed or fabricated non-null Metal device falls back.
The future A6 adapter must verify that the actual display service returns the
expected absent-Metal device result; this study does not execute that lookup.

The renderer's surface formats, IOSurface ownership, fences, display methods,
filters, blur cost and stock backboard watchdogs remain runtime gates.
The GPU finding proves a usable-looking selection route exists in stock 14G61;
it does not prove responsive SpringBoard or full GLES-app compatibility.
Private receipts: `quartz-focused-disassembly.json`,
`quartz-stub-bindings.json`, `backboard-launch.json`,
`QuartzCore-metadata.json`, and `cache-slide-report.json`.
The cache has slide-info v2: mask `0xe0000000`, value-add `0x1a000000`.
Pointer decoding and section-offset correction occur only in analysis copies;
Apple executable instructions and the original cache remain unchanged.

## Security and private data

The targeted manifest and kernel do not contain an AppleSEPManager/controller
provider. The `com.apple.kpi.dsep` pseudoextension name is not evidence of a
physical SEP. AppleKeyStore is still required at root: bundle version 2,
`IOResources` provider, `IOKit` resource match and
`AppleKeyStoreUserClient`. Its dependencies include
`IOCryptoAcceleratorFamily`, `AppleEffaceableStorage`,
`AppleCredentialManager`, corecrypto and AMFI. Those are concrete new binding
requirements.

The AppleKeyStore executable contains the expected IOAESAccelerator lookup
and explicit failure diagnostics for missing AES, unavailable UIDPlus and
failed encryption. These strings identify dependencies, not a complete
proof of selector semantics. The executable also contains an effaceable-storage
fake-key diagnostic; this study neither enables it nor treats it as an
acceptable replacement for proving the stock private-volume lifecycle.

Actual MobileKeyBag client calls resolve to `IOConnectCallMethod`:

| Client | Address | Selector |
| --- | --- | --- |
| Create bag | `0x1c73fee6` | 2 |
| Wrap key | `0x1c7406b6` | 10 |
| Unwrap key | `0x1c740786` | 11 |
| Unlock bag | `0x1c73fd6e` | 12 |

They pass handles, scalar counts and structure buffers, not just a CBC request.
Supporting a **new synthetic private volume** is plausible by implementing
an exact-build original crypto provider with deterministic synthetic device
keys, correct key selection, wrap/unwrap, persistence and effaceable storage.
This is an inference, not an accepted runtime result. It does not decrypt an
existing real iPhone's data or reproduce its UID key. The current 7E18 AES
service rejects nonzero UID/GID selectors; its existing acceptance cannot be
promoted to this keybag contract. First gate is stock create/save/load/
lock/unlock and protected-file read/write across restart, with failure cases
and signing checks intact. No Apple/carrier services are needed for that
local gate.

Current local-activation authorization explicitly covers 4A102 and 7E18 only.
A future 14G61 UI trial must stay within its separate authorized scope;
this read-only study does not extend activation permission.

## CPU, MMU and platform

Kernel Mach-O is ARM32/ARMv7s; startup PC is `0x80007084`. Its actual banner
at file offset `0x39042c` identifies Darwin 16.7.0, built 26 July 2017,
`xnu-3789.70.16~21/RELEASE_ARM_S5L8950X` (`kernel-banner.json`).
`_arm_hardware_page_size` at `0x8037de98` contains **4096**. Startup writes
TTBR0/TTBR1/TTBCR and DACR, and does not impose a 16 KiB AArch64 granule.
This measured 4 KiB compatibility does not prove identical translation,
cache, atomics or ARMv7s instruction semantics on A53.

A substantial Apple implementation-defined CP15 sequence is executed during
startup, before launchd. Examples are opcode1/CRn/CRm/opcode2 tuples:

- `(3, c15, c0, 3)` read/write at `0x80007378` / `0x80007380`;
- `(1, c15, c0, 4)` at `0x80007394` / `0x8000739c`;
- additional startup accesses to c15 c0 with opcode1 1/3/4,
  c15 c2 with opcode2 0/2, and c15 c3 opcode2 6 through `0x80007448`;
- cache-maintenance writes `(0, c15, c14, 1/0)` at
  `0x800d40c2` / `0x800d40d8`, plus c15 c10 forms;
- private status `(1, c15, c2, 5)` at `0x800d490c`;
- private read-modify-write `(1, c15, c0, 2)` at
  `0x800d5c04` / `0x800d5c0c`.

A53 EL2 TIDCP is not a blanket trap for arbitrary c15 accesses. A bounded
synthetic architectural test must establish whether each access traps to
EL2, becomes undefined at EL1 or has host-specific behavior, and establish
required semantics before guest execution. This is an early feasibility gate,
not permission to ignore unknown operations.

The timebase path is inspectable: `_mach_absolute_time` at `0x800dea20`
reaches an ARM helper at `0x80007ff8`. It reads CP15 c14 with MRRC opcode 0,
and nearby timer access uses MRC/MCR `(0, c14, c3, 0)`, with per-CPU overrides.
Interrupt delivery is Apple **AIC v1**, not the old S5L8900 VIC: the device tree
maps `aic,1` at ARM-IO bus offset `0x0f200000`, translated to
`0x3f200000`, size `0x10000`; AppleInterruptController is prelinked.
Boot-console UART6 is `uart-1,samsung`, version 1, translated physical
`0x32b00000`, size `0x1000`, IRQ 27. CPU0/1 are `apple,swift` / `ARM,v7`.
These are discovery/address ABI facts; the full AIC register contract,
interrupt dispatch function ABI and timer delivery still need implementation
research. Private receipts: `kernel-verified-focused-disassembly.json`,
`kernel-mach-time-real.json` and `dtree-selected.json`.

The public [XNU 3789.70.16 osfmk tree](https://github.com/apple-oss-distributions/xnu/tree/xnu-3789.70.16/osfmk)
has i386/x86_64 but no arm or arm64 directory, verified through its actual
catalog. Generic public XNU helps VM/IOKit contracts; it does not supply this
exact Swift bring-up. Do not claim current public ARM64 XNU fills that gap.

## Carryover, effort and first gates

The original A64 hardware code and recovery discipline carry over: MMC2,
DE2/TCON, touch I2C, battery RSB, OV5640/CSI/DMA/JPEG and MUSB foundation.
Every 14G61 kernel address, vtable, ABI, pointer ownership and process binding
must be rediscovered. Modern backboardd HID events, IOAccelerator/surfaces,
ISP camera contracts and battery power-source registration are not binary
compatible with the 7E18 adapters. USB enumeration is still unaccepted on
7E18, so it is a research foundation rather than a completed reusable feature.
Selector/RTC recovery/isolated staging need profile metadata, not a new selector.

Rough one-engineer estimates, contingent on CPU and keybag gates and excluding
commercial polish, cellular and full GPU-app support:

| Milestone | Cumulative effort | Acceptance |
| --- | --- | --- |
| CPU entry and UART | 2–5 weeks | Stock kernel with explicitly recorded original CPU/UART adapters reaches real kernel UART in isolated QEMU; all exercised private CP15 operations are understood and errors remain visible |
| Stock launchd | 6–12 weeks | Exact-build storage, clock and crypto providers permit stock launchd with root mounted correctly; durable synthetic keybag gate passes |
| Software SpringBoard | 16–32 weeks | Stock backboardd selects SWContext, a readable home/setup UI responds to touch, and repeat boot/recovery preserves protected volumes |

These estimates are inference and can increase substantially if AIC/CP15,
keybag, modern display fences or watchdog policy prove incompatible. No
porting or runtime gate was attempted by this feasibility study.
