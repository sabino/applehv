# 10B500 QEMU: original GPIO publication passes

Date: 2026-10-07. AHV-058, QEMU only. The smallest publication step in the
[GPIO plan](10b500-gpio-adapter-plan.md) now passes. The original adapter maps
A64 PIO, verifies PH4 input and PH11 reset-output transfers, and publishes the
stock function-provider identity and named interrupt controller. UART records
both verification and publication. Registration is accepted only after a
nonblocking, locked lookup returns this exact controller object.

The next honest fault is stock `AppleS5L8920XPerformanceController`: PC
`0x8078a08c` reads its absent Samsung register at physical `0xbf100010`.
QEMU rejects that read; no fake register, successful stub or fault suppression
was added. Normal Darwin startup banner and launchd remain false. The
authentic version string appears only in stock panic metadata.

## Scope and implementation

New files are isolated from the accepted 4A102/7E18 profiles:

- `platform/native/ios6-10b500-gpio/`: original empty-admission frontend,
  exact-build native bindings and entry/interworking metadata.
- `applehv/ios6_10b500_gpio.py`: exact original method-range and vtable guards,
  slot bounds, unrelated-byte preservation and deliberate traps for padding.
- `scripts/run_ios6_10b500_gpio_qemu.py`: separate bounded builder/runner.
- `tests/test_ios6_10b500_gpio.py`, `tests/ios6_gpio_frontend_test.c`: six
  focused tests, independent of private Apple firmware.

The existing QEMU runner and shared bindings/build files are unchanged.
The separate runner composes the adapter immediately after the unchanged
timer staging function through a temporary, synchronous process-local
callback, restoring that function in `finally`. It uses the existing UART,
timer, exact zero-NVRAM-placeholder omission and absent-PRAM omission. There
is no additional tree pruning, storage backend or network backend.

The original decoded kernel whole-file hash is checked by `stage_kernel`
before any adapter composition. The new guard then checks the still-original
GPIO method interval `0x8078804c..0x807887c8` (1,916 bytes), SHA-256
`00d946e52cdd2b5ef608c92a917cdaa6cae9f22b72c04c8765eb69f00710176a`,
and the original 900-byte vtable at `0x8078d758`, SHA-256
`6f91d93e03e0023256fb03e75b306f09bc78d791de49f7c80b4f5677222394c5`.
It replaces only that code interval. The following GPIOFunction constructor,
metadata, original vtable and every other kernel byte remain unchanged by
this adapter.

The final native text occupies 1,900/1,916 bytes of that already executable
range. Static state begins at `0x81000400`, after existing UART/timer state,
and ends at `0x810007ac`. The loader initializes that module region to zero.
Its vtable is copied privately at runtime from the original, with independent
10B500 slot overrides. No legacy vector is allocated or passed to inherited
Samsung vector methods. Destruction, deletion, stop and free remove only
this owner's function/controller visibility, restore and verify its owned
PIO fields, restore the original vptr, then delegate to the measured base
operation. The I/O mapping and static table are kernel-lifetime resources;
the mapping is reused across partial-start retries, with no heap context
or frontend table to free. Guest teardown itself is not a runtime acceptance
result; its partial-start and owner ordering are verified synthetically.

All client mappings remain empty. A `newAppleARMFunction` request returns
`0xe00002bc` with a null object, avoiding stock's generic-function fallback
on `0xe00002c7`. Unknown platform calls return unsupported without touching
an argument whose output ABI is unknown. IRQ registrations return unsupported;
the handler accessor returns null and sharing returns false. Raw/vector
primitives with no truthful error channel panic explicitly. None claims
working pins, IRQ delivery, buttons or touch. No client-creation demand was
observed before the next performance-controller abort.

## Two exact ABI corrections before the passing run

These were adapter mistakes, retained as failed-run evidence, rather than
missing hardware being marked successful:

1. Stock uses `#interrupt-groups` and `InterruptControllerName`. OSData's
   `metaClass` const pointer at `0x802f5050` points to its initialized
   `gMetaClass` **object** at `0x8033ee9c`; OSSymbol's pointer at `0x802f5954`
   likewise points to object `0x8033efe0`. Stock's indirect-import sequence
   has two loads. An extra load from the object itself instead passes its
   vptr to `safeMetaCast`, causing a rejected start. The corrected binding
   passes the object address. Private original literal/import evidence and
   the first reached adapter trace establish this distinction.
2. Mutex routines `0x800811d0`/`0x80081380` are ARM. Absolute NOTYPE
   linker-script symbols generated Thumb BL calls, causing a native
   interworking failure after real PIO verification. Original assembly
   metadata now marks these exact addresses as ARM STT_FUNC. The compiled
   output uses BLX and a real interworking tail-call veneer. A focused test
   checks emitted instructions, rather than assuming pointer parity proves
   call mode. No Apple instruction bytes are embedded in that metadata.

The controller registry global is `0x8031f1fc`: dictionary pointer then lock
pointer. Both original register/lookup literal references independently
resolve there. Original register returns zero regardless of dictionary
insertion success. The adapter verifies actual dictionary identity under
that lock and removes only a matching owner during cleanup.

## Bounded execution evidence

Private outputs remain in ignored `work/ios6-qemu-20261007-001/`:

| Run | Result |
| --- | --- |
| `gpio-publication-001` | Sandbox denied local Unix QMP socket; no guest execution |
| `gpio-publication-002` | Guest attempt 1: incorrect metaclass guard rejected GPIO start; timer progressed; stock performance-controller abort |
| `gpio-publication-003` | Guest attempt 2: real native PIO verified; ARM/Thumb mutex binding failed before publication |
| `gpio-publication-004` | Guest attempt 3: real PIO and named publication pass; next unsupported stock performance-controller read stops the run |

The final run was bounded to 20 seconds and an 8 MiB trace, with first-fault
termination. It actually stopped at the new guest fault; trace is 6,663,221
bytes and UART is 2,170 bytes. All four original inputs were verified unchanged.
No phone, physical-storage, automount or external QEMU source action occurred.

| Final input/artifact | SHA-256 |
| --- | --- |
| Original decoded 10B500 kernel | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` |
| Original archived N88 tree | `6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad` |
| Pinned QEMU executable | `fc5b34c3af2f48b774d5b683f0544dfad9469b58ec4b7b76972767a52f28c01c` |
| PinePhone QEMU DTB | `01f56904c6435ac9e55915bf333161372fcba73f8ef2dd91aaa2c820202737e6` |
| Staged kernel memory | `4c189d2795a5edc0929267052abdf7bae8fcdf2bb559521f18138b13038eb619` |
| Staged tree, same as prior timer/NVRAM step | `e77b8547ef362b779cf41b9bcd44f35a70a5c1d2b630322ea743cf6a0bc950cc` |
| Original adapter raw text | `407981df8198d01e3d1f8d62e886f98783c5e839123df9481bdeb1852e2e3593` |
| UART | `ff9e1ea2cf67955fc190511eab8bff517e366148633966fa8fac11b20154a323` |
| Instruction/exception trace | `d99f3f55f8e1dc7a68725880ff0fb37134a55dec048a4cf5b4cb1af826440407` |
| `gpio-report.json` | `a92c9e8dc2961056eff2be8cab66d7250f94e0db9635e942eb7948c35df4f375` |

At 1.020/2.030 seconds, matched stock timer IRQ/return counts advance
10/10 → 117/117, with no unexpected IAR and measured CNTFRQ 24 MHz.
Observed stock current-thread changes advance 3 → 5. This establishes
timer and scheduler progress. Those periodic snapshots precede GPIO startup,
so their zero GPIO context is not claimed as a post-publication registry
capture; publication proof is the explicit native lookup followed by UART.

The final UART next-fault context is PC `0x8078a08c`, LR `0x80788d69`,
DFSR `8`, DFAR `0xc517d010`. QEMU's first unsupported transaction is a
four-byte read at physical `0xbf100010`. The software-controlled virtual
mapping differs across runs; physical address and stock instruction agree.

## Validation and next gate

Six focused tests pass: exact method/vtable guards and negative fixtures,
unrelated-byte preservation, code/data/entry alignment bounds, sanitized
partial-start and teardown ordering, duplicate-owner protection, null/error
creation policy, shared PIO RMW/failure behavior, and real ELF closure plus
ARM interworking. Tests run address and undefined-behavior sanitizers;
LeakSanitizer alone is disabled because the shell sandbox uses ptrace and
these static-state fixtures allocate no heap. Root owns the combined test/
repository-audit integration checkpoint; this helper did not commit.

The next task should inspect the exact stock performance-controller contract
and its pre-BSD clients before proposing an original A64 service. Do not
invent Samsung performance registers or change the CPU clock. GPIO EINT,
an admitted real input signal, native teardown on guest shutdown, stock
restart, normal startup banner, BSD/root and launchd remain separate gates.
After three guest attempts this implementation step is parked at its passing
publication result. Free space after these bounded runs is approximately
200.8 GB, above the 100 GB guard.
