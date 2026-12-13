# 50. XNU source options for the 4A102 / PinePhone port

Source survey and staged recommendation, 24 September 2026. This document separates inspected source from code built or executed locally. The survey did not build any candidate XNU tree or incorporate Apple or community source.

## Recommendation

Keep the pristine, measured **4A102 XNU 933 ARMv6 kernel as the behavior reference** for the current PinePhone work. Current native diagnostics execute that original kernel with private, staged adapter and platform changes; they do not execute an unchanged image. For an eventual source port, use the ARMv6 `S5L8900XRB` implementation in [darwin-on-arm/xnu](https://github.com/darwin-on-arm/xnu/tree/707bfdc4e9a46e3612e53994fffc64542d3f7e72) as the closest available ARM machine-layer reference. Treat it as a later, 2050-era XNU fork, not as a 933 source tree or a drop-in 1.1.4 kernel. Bracket common Mach, BSD and IOKit changes with Apple’s XNU 792.6.22 and 1228 source pins; neither public tree contains the ARM kernel implementation.

This is a staged source evaluation, not a direction to replace the running 933 kernel now. A 64-bit XNU would add a separate 32-bit userspace compatibility port and is not the closest path to the current target.

## What the target identifies as

The local iPhone IPSW identifies product version **1.1.4**, build **4A102**. Its hash-pinned kernel prints:

```text
Darwin Kernel Version 9.0.0d1: Wed Dec 12 00:16:00 PST 2007;
root:xnu-933.0.0.211.obj~2/RELEASE_ARM_S5L8900XRB
```

The kernel itself therefore supplies both the Darwin string and the XNU build string; do not relabel this image as Tiger 10.4.3 or identify its XNU build as 1228. These are distinct release identities. The local inventory and hashes are recorded in [the 4A102 inventory](20-iphone-1g-4a102.md) and [the native-port plan](21-pinephone-native-port.md).

Apple’s official [iOS 1.1.4 distribution tree](https://github.com/apple-oss-distributions/distribution-iOS/tree/iphone-114) contains `.gitmodules`, JavaScriptCore, WebCore and release metadata, but no XNU source entry. The official [Mac OS X 10.4.3 distribution pin](https://github.com/apple-oss-distributions/distribution-macOS/tree/mac-os-x-1043) points to XNU commit [`a4e089e7e528cbf0904e4c5fbe13f6ae65a00d1d`](https://github.com/apple-oss-distributions/xnu/commit/a4e089e7e528cbf0904e4c5fbe13f6ae65a00d1d), tag `xnu-792.6.22`; its [`config/MasterVersion`](https://github.com/apple-oss-distributions/xnu/blob/xnu-792.6.22/config/MasterVersion) is `8.3.0`. The official [Mac OS X 10.5 distribution pin](https://github.com/apple-oss-distributions/distribution-macOS/tree/mac-os-x-105) points to XNU commit [`e13b1fa57645afc8a7b2e7d868fe9845c6b08c40`](https://github.com/apple-oss-distributions/xnu/commit/e13b1fa57645afc8a7b2e7d868fe9845c6b08c40), tag `xnu-1228`; that tree’s `MasterVersion` is `9.0.0`. These Mac source pins are useful release brackets, not the 1.1.4 iOS kernel source.

## Apple-published ARM source availability

The exact `xnu-933` tag lookup in Apple’s official [XNU tag refs](https://api.github.com/repos/apple-oss-distributions/xnu/git/matching-refs/tags/xnu-933) is empty. This is a statement about the inspected official Git refs, not proof that no Apple archive has ever existed.

The nearest useful common-core references are:

| Apple tag | Pinned commit | `MasterVersion` | ARM implementation |
| --- | --- | --- | --- |
| [`xnu-792.6.22`](https://github.com/apple-oss-distributions/xnu/tree/xnu-792.6.22) | `a4e089e7e528cbf0904e4c5fbe13f6ae65a00d1d` | `8.3.0` | No `osfmk/arm`, `pexpert/arm`, or `osfmk/conf/files.arm` |
| [`xnu-1228`](https://github.com/apple-oss-distributions/xnu/tree/xnu-1228) | `e13b1fa57645afc8a7b2e7d868fe9845c6b08c40` | `9.0.0` | No `osfmk/arm`, `pexpert/arm`, or `osfmk/conf/files.arm` |

The same source-directory check found no ARM kernel implementation in representative later official tags `xnu-1456.1.26`, `xnu-1504.15.3`, `xnu-1699.32.7`, `xnu-2050.48.11`, or `xnu-2422.115.4`. A README mention or an architecture name in a release description is not implementation evidence; the distinction here is that the ARM source directories, source lists and machine configuration files are absent from those trees.

The earliest official Apple XNU tag found in this survey with both real `osfmk/arm` and `pexpert/arm` implementation trees is [`xnu-4570.1.46`](https://github.com/apple-oss-distributions/xnu/tree/xnu-4570.1.46), commit `76e12aa3ea3036173a61fa1081c3be890e626e79`. It includes [`config/MASTER.arm`](https://github.com/apple-oss-distributions/xnu/blob/xnu-4570.1.46/config/MASTER.arm), [`osfmk/conf/files.arm`](https://github.com/apple-oss-distributions/xnu/blob/xnu-4570.1.46/osfmk/conf/files.arm), [`pexpert/conf/files.arm`](https://github.com/apple-oss-distributions/xnu/blob/xnu-4570.1.46/pexpert/conf/files.arm), and the ARM make fragments. This is a genuine ARM32 source/build structure, but much later than 933. The checked tag sequence had no ARM directories through `xnu-3789.70.16`; the “earliest” claim is scoped to the Apple public Git tags inspected.

The [4570 README build instructions](https://github.com/apple-oss-distributions/xnu/blob/xnu-4570.1.46/README.md) describe `make SDKROOT=<sdkroot> ARCH_CONFIGS=<arch> KERNEL_CONFIGS=<variant>`. `makedefs/MakeInc.top` selects `ARM` for embedded platforms. Those are general source-tree build requirements; they do not establish a reproducible 933 or 4A102 kernel build. No source tree was built in this survey.

## Closest ARM machine-layer reference: darwin-on-arm

The most relevant inspected ARM32 source is [darwin-on-arm/xnu at pinned commit `707bfdc4e9a46e3612e53994fffc64542d3f7e72`](https://github.com/darwin-on-arm/xnu/tree/707bfdc4e9a46e3612e53994fffc64542d3f7e72). `winocm/xnu` redirects to this same repository. Its [README](https://github.com/darwin-on-arm/xnu/blob/707bfdc4e9a46e3612e53994fffc64542d3f7e72/README) lists ARMv6 `S5L8900XRB` and `ARM_RVEB_V6` configurations as well as ARMv7 targets. The [S5L8900 platform expert](https://github.com/darwin-on-arm/xnu/blob/707bfdc4e9a46e3612e53994fffc64542d3f7e72/pexpert/arm/pe_s5l8900x.c) is useful as a model for the *shape* of board-specific UART, VIC, timer and dispatch code.

It is not contemporaneous with XNU 933: the fork’s newest named tag is `xnu-2050.48.17.1`, and the inspected master’s `config/MasterVersion` is `13.0.0`. Its README says ARMv6 builds need Xcode 4.4.1 or similar and describes Linux cross-build work as unfinished. This survey did not build or boot that fork. Its ARM64 subtree is only a partial reference, with stubs and no `pexpert/arm64` tree at the pinned commit. Do not reuse its S5L8900 register accesses on PinePhone hardware.

The later [Darm64/XNU pin `8de0e0a3ce559d1fb800f82bb13833472b6c52e3`](https://github.com/Darm64/XNU/tree/8de0e0a3ce559d1fb800f82bb13833472b6c52e3) is an optional ARM64 bootstrap reference, not an ARMv6 or 4A102 base. Its `MasterVersion` is `19.3.0`; its BCM2837 configuration and build notes demonstrate a separate, platform-specific toolchain path. It has not been built or run here.

## Linux-on-iPhone peripheral reference

The user-supplied [fergy/iPhone_kernel_26](https://github.com/fergy/iPhone_kernel_26/tree/3841858a6bafa3f6a6cc41fd7c114864b31b64a8) was inspected at commit `3841858a6bafa3f6a6cc41fd7c114864b31b64a8`. Its [Makefile](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/Makefile) identifies Linux 2.6.32.9. Its machine source attributes the platform work to iDroid. This supplies another original-hardware reference; it is not the missing XNU 933 ARM source or a replacement capable of running the Apple root filesystem unchanged.

The [platform configuration](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/arch/arm/mach-apple_iphone/Kconfig) explicitly lists iPhone 2G, iPhone 3G and iPod touch 1G. The README contains version/test claims inconsistent with the inspected Makefile and platform choices, so those claims are not promoted to local support evidence. No kernel from this repository was built or run.

| Inspected source | Concrete use in AppleHV |
| --- | --- |
| [MBX register definitions](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/drivers/gpu/mbx/mbx1defs.h) | Names product/core IDs, interrupt status/mask/clear, render-complete and TA-complete bits and reset domains. Compare against actual Apple accesses and the existing MBX model; a header alone is not a complete rendering implementation. |
| [Linux MBX module source list](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/drivers/gpu/mbx/Makefile) | Identifies memory, mapping, I/O and LCD integration components worth reviewing. These Linux services do not directly implement the Apple IOKit interface or drive Mali. |
| [iPhone framebuffer driver](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/drivers/video/iphone-fb.c) | Shows framebuffer window addressing, 320x480 RGB565 buffers and frame interrupt completion. Its writes to LCD offsets 0x14/0x18 independently agree with the existing reference model's mask/status/acknowledge path. This is S5L8900 display behavior, not A64 panel initialization. |
| [Board devices](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/arch/arm/mach-apple_iphone/iphone.c) and [ISL29003 driver](https://github.com/fergy/iPhone_kernel_26/blob/3841858a6bafa3f6a6cc41fd7c114864b31b64a8/drivers/misc/isl29003.c) | Identify the same ambient-light sensor seen in the captured SpringBoard worker. Board source uses address literal 0x88; its custom I2C adapter uses wire-address notation. Sensor command/control registers are useful for decoding the pending operation, without claiming it caused every startup wait. |

The MBX comparison finds that the named core register/interrupt bits are already largely present in our QEMU model. The Linux code adds independent corroboration and an IRQ-polarity review opportunity; its ioctl/mapping/service plumbing supplies neither a GPU command decoder nor a complete OpenGL implementation. An included `iphone3g_display.h` is absent from the inspected tree, so completeness must not be inferred from its module Makefile.

The complete recursive file listing and selected text sources were retained privately with source hashes under `work/iphone-linux-source-survey-001`. The README states that firmware blobs are included elsewhere; no firmware was downloaded in this survey and no full clone was needed. File-specific license headers remain authoritative for any future source reuse; the inspected MBX header declares GPLv2 and is not incorporated into the MIT scaffold. Immediate priority is comparison with the measured display/sensor waits, followed by any independently validated QEMU or native-adapter change.

## ABI boundary already measured in 4A102

The embedded 4A102 block driver’s completion helper calls its action using the observed legacy split-word convention: `r0=target`, `r1=parameter`, `r2=status`, `r3=actual_bytes.low`, and the outgoing stack word at `[sp]=actual_bytes.high`. An ordinary AArch32 EABI function call places a 64-bit fourth argument differently. The original bridge in `platform/native/pinephone-xnu-storage/complete.S` converts the EABI call to this observed callback shape.

The original guest CPU probe validates that convention with synthetic ARM and Thumb receivers, nonzero high and low byte-count words, argument checks, `r9` preservation, a null action and an ordinary-EABI negative control. That probe isolates the bridge. Later private integrations exercise actual XNU storage callbacks through it: the MMC provider reads and writes sectors, XNU mounts HFS volumes, and a native writable-storage diagnostic reaches launchd's `BOOT_TIME` message. See [the measured legacy-completion record](44-legacy-storage-completion-abi.md), [native MMC results](45-pinephone-native-mmc-storage.md), [HFS mount result](46-pinephone-hfs-root-mount.md), and [writable storage/userspace progress](49-pinephone-writable-storage.md). Those integrations still do not establish the full Darwin C++ ABI or module packaging compatibility. They use original XNU 933 with private staged adapters on partial PinePhone QEMU, not an unchanged production image or a physical phone.

## Staged evaluation

1. **Preserve the current reference.** Keep the pristine, hash-pinned 4A102 XNU 933 input unchanged as the behavior oracle. The current diagnostic executes that original kernel with staged private changes. Keep the iPod 1.1.4 userland/syscall contract as the acceptance target.
2. **Bracket common-core drift.** Diff the public `xnu-792.6.22` and `xnu-1228` BSD/Mach/IOKit interfaces around the 933 kernel’s observed calls. Verify every candidate interface against the private 933 binary; nearby version numbers alone do not prove an ABI match.
3. **Use ARM32 source as a porting reference.** Inspect darwin-on-arm’s S5L8900 ARMv6 initialization and build integration, then implement PinePhone A64 support as original code in the project’s isolated adapter layers. Port concepts rather than Apple or third-party source until each file’s license and provenance is reviewed.
4. **Require a narrow build/boot gate before expanding.** Build an original AArch32 A53 kernel or diagnostic with a verified toolchain; reach early PinePhone UART and timer through an original platform expert; then check exception/MMU behavior, Mach and BSD interfaces, C++ runtime compatibility, syscalls, dyld and loader behavior against 4A102. A boot logo, later-kernel shell, source inspection or cross-build alone does not validate iPhone OS 1.1.4 userspace.

The synthetic callback probe, integrated XNU storage callbacks, HFS mount, and launchd startup are separate evidence layers. The latest userspace result is launchd's `BOOT_TIME` message, not a complete userspace session. Physical PinePhone execution remains a separate requirement.

## Scope and provenance

The Apple facts above were checked against official Git tag refs, resolved commits and recursive source trees, and the Apple distribution repositories. Community-fork facts come from the pinned repositories linked above and are not Apple releases. The source survey did not install tools, clone full repositories, compile source, boot kernels, change the 933 binary or incorporate third-party code. The measured callback facts come from the hash-pinned private kernel analysis and original synthetic CPU probe recorded locally; they are not inferred from later public headers.
