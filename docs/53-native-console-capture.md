# 53. External capture of the native XNU video console

AHV-020 now records the original kernel's video-console character stream through UART while retaining guest-rendered text on the QEMU framebuffer. Two bounded headless runs capture the Darwin banner, driver startup, filesystem checks, both HFS mount lines, launchd `BOOT_TIME` and subsequent service messages. Screenshots are still useful for pixels; they are no longer required to read these boot messages.

## Original implementation

`platform/native/pinephone-xnu-console/` contains a small original C dispatcher and a Thumb entry bridge. It forwards each input byte to the supplied serial callback, then to the original video callback, preserving unit and line arguments. The bridge preserves r9 and aligns the stack before calling EABI C. It allocates no memory, formats no messages and supplies no hardware addresses. Private integration provides the two callbacks and changes the selected console dispatch pointer in a checked staged kernel copy. The retained source kernel is unchanged.

The builder produces a relocatable AArch32 object with one unresolved symbol, `ahv_console_tee_bindings`. It checks exported entry points, stable source hashes, relocatable type and absence of the checked SIMD instructions; compiler options disable floating-point/vector generation. The generic cross-build is separate from private kernel integration. Both builds produce object SHA-256 `44c991e75a592b7c71131804f6e3be4244261edc5f4d980b3afc7639c90fab23`; the second builder version keeps intermediate filenames distinct from its final output.

## Executed evidence

Private runs `work/native-xnu-console-run-001` and `002` use the existing partial PinePhone contract machine, quiet MMC module, `serial=0`, video text mode and snapshot storage. They run for 90.08 and 91.42 seconds, exit through QMP, preserve all input hashes and leave the working card unchanged. Raw UART captures contain 40,792 and 40,793 bytes. Each run retains a paused framebuffer screenshot and a text file normalized by removing CR bytes. Raw captures remain authoritative: existing console/serial newline handling can add carriage returns, and concurrent messages can interleave.

This captures the selected console dispatch path plus existing UART diagnostics. It is not an atomic log transport, a collection of every syslog file, a complete mirror of graphical output, or proof that every kernel print route passes through this hook. Quiet MMC logs cannot establish detailed sector-write correlation. Both runs are headless; the earlier user-visible QEMU and companion terminal were closed at the user's request.

Host tests check byte values including NUL, CR, LF and high-bit characters, argument forwarding, order and absent callbacks. Two Python tests exercise the actual cross-build and no-overwrite behavior. `make test` passes seven CTest cases and 187 Python tests. No physical phone or storage device was accessed. See [compact evidence](../validation/pinephone-native-console-capture.json) and [contract](../specs/guest/native-console-capture.json).

## What the extra visibility establishes

| Observation | Interpretation and remaining question |
| --- | --- |
| RootDomain client attach/detach messages also occur in the working iPod reference | These lines alone do not establish a power-management failure. |
| `/etc/mach_init.d` and BTServer log-path errors occur in both paths before further startup | The first is nonfatal in these observations. Missing `/var/logs/BTServer` impedes that service's log opening; fixing its directory is not evidence of Bluetooth support. |
| HFS reports minor bitmap/header repairs before the mounts | Sector readback is not a filesystem-integrity guarantee. Investigate clean shutdown and filesystem checks separately. |
| SpringBoard PID 15 exists with five threads in a paused snapshot | This proves process creation, not a usable home screen. |
| Its main thread is in `pthread_cond_wait` through the semaphore-wait syscall | Identifying the application caller requires its saved user stack; this does not identify a graphics wait. |
| Another SpringBoard thread waits in AppleISL29003 ambient-light sensor I2C access | This is a concrete outstanding legacy peripheral dependency. Its causal relationship to the main-thread wait remains unproven. |
| Native logs show CLCD/MBX startup without the later provider registrations and user-client opens seen in the reference | Trace their startup return points to distinguish a wait from failure and identify the exact required service. IOCoreSurfaceRoot itself has registered. |

Exact binary addresses, private bindings, process snapshots and the proposed breakpoint ladder remain in ignored local evidence. Raw exception counts include normal demand paging and first-use VFP handling; the capture does not classify every exception as benign or fatal.

## Next acceptance

Capture the CLCD/MBX startup frontier and SpringBoard caller stack in a bounded, read-only debugger run. Then implement the required native driver contract or truthful unavailable-device behavior and require observed service registration and graphical progress. Preserve the software-rendered iPod reference for comparison. A complete PinePhone display engine, panel, input path, accelerated GPU and native SpringBoard session remain unvalidated.

## Reproduction boundary

```sh
python3 scripts/build_pinephone_xnu_console.py --out work/console-next
make test
python3 scripts/audit_repo.py
```

These public commands build/test original source only. Reproducing the private native runs additionally requires the exact local firmware, checked bindings, staged adapters and disk artifacts; this chapter does not distribute them or claim the object alone boots iPhone OS.
