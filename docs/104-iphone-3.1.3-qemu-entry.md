# 104. iPhone OS 3.1.3: early native-port execution in QEMU

On 2 October 2026, the adapted original iPhone1,1 **3.1.3 / 7E18** kernel
reaches IOKit root-device discovery in the partial PinePhone QEMU machine.
It waits for `disk0s1`. The final 15.023-second run has no Undefined
Instruction or Data Abort exception, and the last sample at 14.015 seconds
records 1,711 timer interrupts and 1,711 completed XNU clock callbacks.
The native read-only A64 RTC initializes the calendar.

This is an early kernel milestone. No disk is attached, no root filesystem
mounts, and no launchd, SpringBoard, display or touch executes. Nothing is
staged on the phone. The [compact evidence](../validation/iphone-3.1.3-qemu-2026-10-02.json)
and [entry contract](../specs/guest/7e18-kernel-entry.json) delimit the result.
[Chapter 103](103-iphone-3.1.3-and-boot-selector.md) records the preceding
extraction and selector work.

## Exact-build entry contracts

The unchanged-kernel runner now selects a reviewed contract by SHA-256,
with an optional matching `--build`. Unknown content or a mismatched build
is rejected. Staging skips empty range markers, requires a file-backed
entry instruction, and bounds segments, tree, arguments and translation
tables. It copies the tree into the new output directory so commas in the
private input path cannot alter QEMU loader options.

| Entry fact | 1.1.4 / 4A102 | 3.1.3 / 7E18 |
| --- | --- | --- |
| Virtual entry | `0xc00607ec` | `0xc0069040` |
| Boot-argument version | 4 | 6 |
| Initial table zeroing/reservation | `0x5000` bytes | `0x9000` bytes |
| Staged kernel extent | 6,698,272 bytes | 8,196,096 bytes |
| Original entry on Cortex-A53 | reaches unsupported ARM1176 PPMR read | reaches the same incompatibility at a new address |

The 7E18 version check and table size come from this exact kernel. Its
arguments are derived from the previously captured N45 4A102 handoff with
reviewed field changes; there is **no captured 7E18 iBoot handoff**. The
complete loader/CPU compatibility contract remains open.

Both final unmodified-kernel diagnostics execute entry, `arm_init` and
`arm_vm_init`, then report the expected PPMR Undefined exception. Their
inputs remain identical. The 4A102 staged kernel, arguments, handoff image
and execution trace reproduce the earlier baseline hashes, including trace
`2f3f44c22a6c0555e27a5333d96c9ff823f8f2f935a4e2b993ba5b5a6edc6e9a`.
This checks entry regression, not a new full 1.1.4 userland regression.

## Reused adapters and the root-device wait

The isolated integration stays in ignored
`work/iphone313-qemu-20261002-001/`. It preserves original kernel/tree
inputs and uses separately staged memory. Only original adapter source,
addresses, hashes and observations enter the public repository.

The existing A53 nonsecure physical-timer/GIC implementation and A64
read-only RTC implementation compile **without source changes** against
newly inspected 7E18 bindings. The per-CPU timer fields and timebase callback
contract were checked; the complete 104-byte `ml_init_timebase` body is
identical between these two exact inputs. That agreement is specific to
this interface, not general XNU ABI compatibility.

The new original [UART backend](../platform/native/pinephone-xnu-console/early_uart.c)
takes a kernel mapping callback, uses 32-bit A64 UART0 accesses, bounds
transmit polling and reports timeouts. It does not embed a guest virtual
address or set clocks, pins or baud. Its physical address and register width
follow the [A64 device tree](https://github.com/torvalds/linux/blob/master/arch/arm64/boot/dts/allwinner/sun50i-a64.dtsi);
the existing [console investigation](31-pinephone-xnu-console-diagnostic.md)
records the original register-path evidence. The synthetic host test checks
failed/misaligned mappings, byte I/O, no write on timeout and counter saturation;
the same source executes in the final guest run.

The private diagnostic redirects the UART, early interrupt initialization,
headless console output and calendar initialization to original native code.
It omits the unsupported ARM1176 PPMR read in the staged work copy. That
omission is not a completed reset or A53 memory-attribute port. The adapter
occupies a separately reserved 64 KiB region before the initial tables.
The counter and fixed oscillator fields are set to the measured/modelled
24 MHz; other archived frequency placeholders remain zero. No TCG CPU clock
rate is inferred.

Earlier retained trials explain two necessary platform changes:

- Removing the unavailable Samsung interrupt controller while leaving
  `interrupt-parent` references on CPU0 or UART0 causes an IOKit panic.
  Removing those dangling references permits progress. The native timer
  routes PPI 30 directly; UART is polled.
- Without a calendar provider, `IOKitInitializeTime` waits for the missing
  IORTC service. Rebinding the existing read-only RTC adapter initializes
  actual model calendar time and reaches the wait for `disk0s1`.

The final minimal tree retains the Samsung parent identity and omits most
Samsung children. It is a diagnostic tree, not a complete PinePhone
description. The run does not establish any omitted peripheral. The retained
`timer3`/`timer4` failures, passing `timer5` pre-calendar run and
`timer6/run1` root-device wait remain distinct evidence.

## Storage compatibility is the next gate

The new [read-only ABI map](../specs/guest/7e18-block-device-vtable.json)
checks the exact IOStorageFamily 1.6 table and six common object/meta slots.
The generalized verifier selects the map by kernel hash and checks all
27 storage entries, including 17 pure virtual targets. The 4A102 regression
still checks its original 24 entries and 19 pure virtual targets.

| Measured interface | Existing 4A102 adapter | Inspected 7E18 interface |
| --- | --- | --- |
| Object allocation | `0x54` bytes | `0x54` bytes |
| Object destructor / deleting destructor offsets | `0x08 / 0x0c` | `0x00 / 0x04` |
| `getMetaClass` offset | `0x24` | `0x1c` |
| Meta allocation slot | `0x4c` | `0x44` |
| Copied object table extent needed | `0x3ac` | `0x3b8` |
| Maximum read/write-transfer methods | pure virtual | base defaults |
| Added tail methods | absent | attributed read/write, idle, discard |

The exact table, constructor and adapter observations are compared with
Apple's public [IOStorageFamily-116 header](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-116/IOBlockStorageDevice.h)
and [implementation](https://github.com/apple-oss-distributions/IOStorageFamily/blob/IOStorageFamily-116/IOBlockStorageDevice.cpp).
Content hashes are recorded in the ABI map; that macOS source is a reference,
not asserted to be the exact iOS source.

Consequently, copying the old native nub unchanged would use incorrect
common slots and omit three tail entries even though the familiar storage
method offsets still match. The existing hardware driver remains the
4A102 implementation. The next acceptance is an explicitly selected 7E18
object/meta layout, reviewed descriptor and completion bindings, native
block-device publication, verified capacity and a read-only HFS root mount
on a **new isolated 3.1.3 disk**. Original userspace and a separate data volume
follow that gate.

## Verification and hardware boundary

The final sources pass 48 CTests, 483 Python tests and the focused UART
AddressSanitizer/UBSan run. The full logs and repository audit result are
recorded in the compact evidence.
No QEMU source change was needed. These runs use one Cortex-A53 under TCG,
with no network or storage attached.

The phone's Jumpdrive UART shell responds to the bounded `uname -a` check
and reports its recovery Linux kernel. No partition mount, write, flash,
PMIC change or native 3.1.3 execution occurs. The accepted M68/N45 profiles,
current saved photos and rollback files are not changed. USB block-gadget
attachment was not checked by that UART readiness test.

AHV-033 remains in progress for storage/userspace, remaining native adapter
contracts and eventual selector integration. The visible selector continues
to mark 3.1.3 unavailable. Camera/charging work remains deferred as requested.
