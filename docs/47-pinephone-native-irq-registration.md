# 47. Native IRQ registration and Apple-tree dependencies

Active issue: AHV-020. The partial PinePhone QEMU diagnostic now preserves its A64 GIC timer route when the original XNU CPU driver registers an interrupt handler. The real iPod 4A102 HFS mount routine still returns zero. This advances platform initialization; it does not start launchd or establish a physical PinePhone boot.

## Two distinct startup faults

The diagnostic tree introduced during Samsung power-driver isolation retained three references to the removed provider: CPU idle, bus power gating and AES key control. Runtime tracing showed CPU startup waiting for the missing idle-function parent. The software CPU interrupt controller existed, but its enabled count was zero; VIC registration waited for that count, and AES interrupt-source construction waited for VIC publication.

An isolated private tree copy removes only the optional CPU-idle property, using the kernel's existing no-board-idle-function path. All other tree bytes are preserved. This is a diagnostic without native low-power support. It exposed a second fault: the original interrupt installer overwrote the earlier A64 handler and mapped GIC arguments with its legacy controller callback. Native SGI 1 remained pending. The control run recorded 39,055 IRQ exceptions in 2.83 seconds and stopped at its trace limit.

Debugger observations bracket the actual slot writes. Restoring the native handler and arguments in a separate controlled experiment allows CPU startup, VIC registration and AES interrupt-source creation to advance. The production of a registry object does not establish working Samsung VIC hardware on an A64.

## Original source adapter

[The registration adapter](../platform/native/pinephone-xnu-a53-timer/irq-registration.c) retains the requested CPU, CPU index, controller, callback and callback argument. It calls an injected original installer with the native GIC mappings and SGI handler. This preserves the original installation side effects and CPU metadata. It verifies the resulting callback slots and enabled flag, rejects unsupported CPUs and malformed inputs, and detects repeated attempts or mismatched installation. Its caller must stop on failure.

The legacy tuple is diagnostic metadata, not a peripheral mapping. SGI 1 continues through the existing native handler and XNU clock path; it never invokes the Samsung VIC callback. Unknown interrupt IDs retain the existing diagnostic stop. Native peripheral interrupt dispatch, multiprocessor support and a general IOKit GIC driver remain unfinished.

The relocatable builder includes the new module, keeps firmware entry bindings unresolved, reserves XNU's thread register, and rejects unexpected runtime-helper dependencies or SIMD instructions. Host tests exercise installer substitution, retained metadata, original side effects, invalid configurations, repeat calls and mismatched installed slots.

Private integration initially failed on two binding details: linker alignment moved a Thumb branch site, and an ARM function was called as Thumb. An even absolute symbol in a linker script alone did not correct interworking. The final private stage uses an ARM-typed symbol and verifies the linked `BLX` instruction and exact hook address before boot. These failed experiments remain under ignored `work/`; no Apple bytes, firmware addresses for this hook, or firmware-derived patch are added to the source tree.

## Executed result

The corrected 20.13-second file-backed run reports successful native registration and CPU startup. It completes 80 verified sector reads, selects the HFS root partition and preserves every input hash. The trace contains 2,376 FIQ and 543 IRQ exceptions, zero Undefined Instructions and no panic. It also contains **103 Data Aborts**, compared with 98 in the prior stalled baseline; the additional paths require investigation. Exception totals across different durations are not a performance benchmark.

Separate debugger runs, without corrective memory writes, verify:

- The requested legacy tuple is retained while the installed callback and arguments remain native.
- VIC controller publication returns successfully and AES interrupt-source creation returns a nonnull object.
- `vfs_mountroot` returns zero again; the mount list is populated and the root vnode is still absent.
- AES next requests `function-disable_keys` from the removed Samsung power provider. The platform's secure-root handshake remains pending.

No key-control result, security decision or AES completion was fabricated. Native key/power and cryptographic-service behavior remains the next platform boundary. The original `function-power_gate` reference also remains unresolved. The next acceptance is to implement a supported platform service path, complete the real post-mount handshake, install the root vnode and reach the init executable loader.

## Dependency checker

```sh
python3 scripts/check_apple_tree_dependencies.py --tree /path/to/private/apple-tree.bin
python3 scripts/build_pinephone_xnu_a53_timer.py --out work/timer-build-next
make test
python3 scripts/audit_repo.py
```

The checker reads a bounded file without editing it. It inventories `AAPL,phandle`, `interrupt-parent` and the parent/operation words of `function-*`, leaving remaining function arguments opaque. Missing targets, duplicate definitions, zero references and malformed lengths are explicit failures. Paths disambiguate equal-name siblings and escape reserved characters. `structurally_valid` concerns these reference conventions only; `hardware_support` is always `not_assessed`.

The baseline reports three missing targets; the CPU-idle diagnostic reports two. This catches dependency errors before future firmware profiles boot, without treating property removal as an automatic repair. The separate raw-property removal helper requires a unique node/property and preserves unrelated padding, children and siblings.

`make test` passed 162 Python tests and six CTest cases. The repository audit and whitespace checks pass. [Compact evidence](../validation/pinephone-native-irq-registration.json) binds source and private artifacts. No physical storage, full PinePhone OS boot, display/touch, Wi-Fi, modem, or application behavior was tested in this step.
