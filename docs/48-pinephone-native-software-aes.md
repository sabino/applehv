# 48. Native software AES and the first userspace execution

Active issue: AHV-020. The private iPod 4A102 diagnostic now supplies an original software AES service on the partial PinePhone QEMU machine. The original platform handshake completes, XNU installs the root vnode and reaches its init-program loader. The trace executes original userspace code. This is an early native-port milestone; a working SpringBoard session or physical PinePhone boot has not been established.

## Service contract

The [CBC adapter](../platform/native/pinephone-xnu-crypto/aes.c) calls the kernel's existing software AES routines through injected bindings. It supports explicit 128-, 192- and 256-bit keys, aligned block counts, unaligned buffers and exact in-place operation. It checks bounded ranges, rejects partial overlap and updates the CBC IV. Temporary key schedules and working blocks are erased. No cipher implementation or firmware bytes are copied into this repository.

The [IOKit service](../platform/native/pinephone-xnu-crypto/service.c) registers its own `AppleHVSoftwareAES` class through the measured legacy metaclass ABI. It inherits the original IOAES family lifecycle, workloop, command gate, command pool, platform callback and completion path. Original veneers preserve the kernel's thread register and align its legacy stack before entering C. The implementation performs actual descriptor reads, software encryption/decryption and descriptor writes. Short transfers return errors.

The native service has no Apple UID/GID fused keys or derived device-key records. Every nonzero key selector is rejected. The private native tree removes the Samsung AES device and the unsupported chosen UID/GID capability properties. It retains the root-prefix policy. It does not emulate Samsung AES registers or claim hardware acceleration.

## Why the root handshake advances

Private binary analysis distinguishes the platform handshake from filesystem authentication. `SecureRootName` classifies the root-device name against the existing prefix and waits for the crypto service callback. The unchanged callback attempts its configured device-key setup; this native service has no such records. Unsupported key requests cannot produce valid records.

The actual root is `disk0s1`, which takes the original non-prefix path. The platform request and completion flags become set while its prefix-match flag remains clear. The original callback and policy remain in force. This work does not add an activation or signature workaround, supply device secrets, or assert that an HFS hash was authenticated.

Read-only debugger stops show the platform call return, successful root-vnode installation and entry to the init-program loader. Subsequent trace records contain EL0 execution and supervisor calls. A binary mapping identifies the early user address range as dyld. A saved exception frame and the current task/process chain identify PID 1 executing a legacy VFP register-save instruction. A one-shot debugger check then stops at the following user instruction: the VFP operation completed after XNU handled its first-use trap. This is successful lazy VFP initialization, not a demonstrated compatibility failure. Repeated stops at the same debugger breakpoint were rejected as duplicate debugger observations after the QEMU trace showed only one real exception.

## Validation and failed controls

The target-side [known-answer probe](../tests/native_aes_kat.c) uses the public [NIST SP 800-38A CBC vectors](https://nvlpubs.nist.gov/nistpubs/Legacy/SP/nistspecialpublication800-38a.pdf), section F.2. All six combinations of key size and direction pass against the real kernel routines. These checks include four blocks, unaligned in-place data, final IV and guard bytes.

The [service probe](../tests/native_aes_service_probe.c) submits requests through the real IOAES family interface. It compares one-block encryption/decryption with the public vector, checks rejected read-only output without mutation, checks rejected UID/GID selectors without mutation, and exercises 8 KiB encryption/decryption across deferred quanta. Its synthetic ciphertext checksum was independently computed with OpenSSL; the checksum is an equality diagnostic, not authentication.

The first service experiment exposed a descriptor-direction error: an output descriptor marked Out-only rejected CPU writes. Swapping the input to that direction also prevented test initialization. The final fixture uses bidirectional descriptors for buffers it reads and rewrites, and keeps an Out-only descriptor as the negative control. No descriptor protection flag is cleared. Apple's later public [IOMemoryDescriptor header](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-1228.15.4/iokit/IOKit/IOMemoryDescriptor.h) names the prepared-read-only flag; the actual legacy binary independently establishes the write rejection.

A subsequent 8 KiB request exposed the inherited family's default quantum exceeding the native adapter's 4 KiB bound. The final service overrides the inherited command-gate action to cap each command's quantum before delegating to the original scheduler. All seven service cases pass, including four successful 4 KiB quanta across the two larger requests. The compact record identifies the executed source hashes.

The host contract test injects a reversible mock to exercise validation and CBC chaining; it is explicitly not an AES correctness test. The freestanding build checks the AArch32 relocatable object, required exports, no unresolved helpers, no SIMD, fixed r9, immutable sources and no-overwrite outputs. Actual AES correctness and IOKit transport are separate guest tests.

## Reproduce the source checks

```sh
python3 scripts/build_pinephone_xnu_crypto.py --out work/crypto-build-next
make test
python3 scripts/audit_repo.py
```

The build produces original relocatable code only. Exact kernel bindings, derived images, firmware and full trace logs remain in ignored private work storage. The [compact evidence](../validation/pinephone-native-software-aes.json) records hashes and distinguishes the bounded ordinary run from debugger observations.

The final 20.11-second service run preserves every input and passes the six cipher and seven service cases. A 55.11-second run of the same source records 10,205 successful sector-read completion lines and ends its UART output with `MACH Reboot`. Before reboot, original userspace prints the mounted read-only HFS root, `mount_hfs: No such file or directory`, launchctl's mount-tool error, an nvram `auto-boot` write error, and launchctl's nvram-tool error. Thus userspace progresses beyond the initial loader and executes these tools. Read-only catalog inspection finds that the original `/private/etc/fstab` requires `/dev/disk0s2` mounted as HFS at `/private/var` with `rw,noexec,nodev`. The mountpoint exists, but the diagnostic GPT card has only partition 1. The missing data device explains the mount failure; the exact subsequent reboot caller still needs observation. Neither run demonstrates a working SpringBoard session. The extended trace records 14 Undefined exceptions and 3,579 Data Aborts; only the separately captured first-use VFP trap is classified. Exception counts alone are not a fatal-fault diagnosis.

The full source suite passes 165 Python tests and six CTest cases.

## Remaining boundary

The descriptor probe does not validate every real userclient's buffer direction or lifetime. Errors after earlier blocks may leave partial output; failed requests must not be consumed as successful ciphertext. Fused-key operations remain unavailable. Storage is still read-only in XNU. This step does not implement the A64 display, touchscreen, power management, Wi-Fi, modem or eMMC path, nor does it establish application behavior or a flashable image.

The next acceptance is a correctly initialized second HFS volume for `/private/var`, real XNU storage writes with fresh-process readback, and tracing `MACH Reboot` to its actual caller/status. The native card currently contains only the read-only root volume. Establish the required writable data-volume and storage contracts before claiming complete userspace startup. Preserve the working iPod reference and the original firmware inputs while adapting that boundary.
