# iPhone2,1 10B500: bounded QEMU bring-up

7 October 2026. This is AHV-058, an isolated QEMU experiment. It has no phone,
physical storage, writable guest disk, network device or Apple/carrier service.
The [10B500 QEMU-only exception](../../AGENTS.md) applies; no activation change
has been used. This is separate from every accepted PinePhone profile.

The passing step is original A64 UART output, architectural timer delivery into
stock XNU, and observed stock thread changes. It does **not** yet satisfy the
requested authentic Darwin banner, clean guest reset, read-only root mount or
stock launchd gates. No iOS UI or physical execution is claimed.

## Preserved inputs and measured handoff

The official iPhone2,1 6.1.6/10B500 IPSW has SHA-256
`37a4b3bb0cbc0cc4c94f4ec2987f23c9207644c2669084084c4a78e8325e6b91`.
Its archive, offline extraction provenance and immutable decoded resources are
under `work/next-ios-feasibility-20261007-001/B/iPhone2,1/`.

| Input | SHA-256 |
| --- | --- |
| `kernel-decoded/Kernelcache.bin` | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` |
| `kernel-decoded/DeviceTree.bin` | `6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad` |
| Pinned QEMU binary | `fc5b34c3af2f48b774d5b683f0544dfad9469b58ec4b7b76972767a52f28c01c` |

The original Mach-O is ARM CPU type 12, subtype 9. Its LC_UNIXTHREAD entry is
`0x80086084`; the measured literal target is `arm_init` at `0x802b9768` and the
measured VM initializer is `0x8007ec5c`. Original synthetic boot arguments use
virtual base `0x80000000`, physical base `0x50000000`, 224 MiB of kernel RAM and
initial tables at `0x51200000`. The entry clears `0xa000` table bytes, not the
7E18 table size. Page size remains 4 KiB.

Boot-argument **version 5 is firmware confirmed**: `0x8027acea` reads the halfword
at offset 2, compares it with 5, and calls stock panic on a mismatch. The first
run's inferred version 6 was rejected by that check and is retained as negative
evidence. Revision 1 is a synthetic handoff choice; no stock 10B500 iBoot
handoff was captured. Entry and PE consumers establish the field offsets, not
every missing bootloader-populated property in the archived tree.

The separate runner stages every loadable Mach-O segment with bounds and
overlap checks. It rejects any different whole-file kernel/tree hash and
creates output directories without overwrite. The accepted profile builders
and their contracts are unchanged.

## Actually reached CPU operations

The untouched version-5 kernel reaches its VM initializer on the Cortex-A53
QEMU model. Initial TTBR0/TTBR1, TTBCR, domain, cache/TLB, CPACR, thread-ID and
ACTLR accesses complete in that model. The entry also executes the CP15
`opc1=1,c9,c0,opc2=2` read/write pair. No unsupported-system-register message or
unhandled Apple CP15 exception was observed in the passing runs.

This is QEMU execution evidence, not proof that every implementation-defined
write is suitable on the physical A53. In particular, completion of the legacy
cache-control accesses does not establish physical register semantics. The
static c15 diagnostic inventory has not been reached by these runs and has
not been emulated or replaced speculatively.

At `0x8024dff8`, stock kernel code uses NEON while VFP is disabled. QEMU reports
an undefined-instruction exception; XNU's original vector handles it and
execution continues. Treating every undefined exception as a failed privileged
operation would have stopped a valid lazy-VFP path. The final runner stops on
an unsupported register with an undefined exception, rejected MMIO, a stock
panic, its time bound, or an 8 MiB trace bound. It does not suppress guest
exceptions or claim decoded blocks alone as successful execution.

## Original adapters and ABI evidence

The shared [`early_uart.c`](../../platform/native/pinephone-xnu-console/early_uart.c)
still drives the actual modeled A64 UART0 at `0x01c28000`, with 32-bit accesses
and register shift 2. The new adapter binds `ml_io_map` at `0x8008874d`, stock
serial initialization at `0x8027c0b4`, and the low-level TX/RX helpers at
`0x8027c328`/`0x8027c374`. Stock serial formatting remains in place; console
putchar callbacks also use this UART. The four-byte serial-getc entry is not
an eight-byte patch site: an initial overlapping veneer was rejected and the
measured low-level helpers are used instead.

10B500 maps the reserved driver RAM execute-never after VM initialization.
The experiment preserves that permission. Its 350-byte original console code
fits inside the replaced serial-init function's measured 624-byte executable
footprint; data lives at `0x81000000`. ARM entry interworks to original Thumb C
code. The timer code uses the replaced platform interrupt-init footprint at
`0x8027b21c`, with data at `0x81000100`. This small entry experiment is not the
memory-allocation design for larger future providers.

The timer uses real modeled GICv2 registers at `0x01c81000`/`0x01c82000` and
nonsecure architectural physical timer PPI30. CNTFRQ is measured as 24 MHz and
checked before success. The archived zero timebase/fixed-frequency placeholders
are populated with that counter frequency; no TCG CPU speed is invented.

| Stock 10B500 contract | Measured binding |
| --- | --- |
| Timebase callback installer | Thumb `0x800885a9`; copies four callbacks into the boot CPU template |
| IRQ installer | Thumb `0x8008855d`; stores handler/arguments at CPU offsets `0xc0..0xd0` |
| Current per-CPU record | Thread record from CP15 TPIDRPRW, then offset `0x4d0` |
| Timebase callback | CPU offset `0x84`; counter bias still at `0x54`/`0x58` |
| Get/set decrementer callbacks | CPU offsets `0x78`/`0x7c`; shadow moved to `0x74` |
| Stock clock interrupt | Thumb `0x8008b4ad` |

The original IRQ frame creation and return stay in XNU. The adapter masks the
timer level, EOIs the full IAR, updates the measured decrementer shadow and
calls the stock clock interrupt. Unknown interrupt IDs are recorded and make
the progress gate fail; no success response for an absent device is added.
Instrumentation only reads TPIDRPRW to record changes in stock current-thread
identity. It never changes thread state to manufacture scheduler progress.

The zero-size/address PRAM declaration is removed from the console/timer work
tree because the board has no Apple PRAM. The archived `/chosen/nvram-proxy-data`
placeholder is also omitted after exact whole-tree SHA-256 and all-zero 8,192-byte
checks: stock 10B500 otherwise loops forever on its zero partition length. This
uses the original missing-property branch and advertises no working NVRAM
hardware. `options` and all unrelated property records remain byte-identical.
The [bounded platform-wait study](10b500-platform-wait.md) records the actual
stacks, parser addresses and single-change trial. A separately selected broad
tree-pruning diagnostic is rejected: stock IODeviceTree code faults on an
expected property absent from that tree. Broad pruning remains parked.

## Bounded results

All reports, original UART output, command/source/input hashes, register
samples and trace hashes are retained under `work/ios6-qemu-20261007-001/`.

| Run | Result |
| --- | --- |
| `entry-stock-001` | Untouched kernel reaches `arm_init`; stock version-6 handoff rejection |
| `entry-stock-002` | Correct version 5 reaches VM init; stock Samsung UART MMIO rejected |
| `console-004` | Actual UART emits the stock panic for the archived zero PRAM declaration |
| `console-005` | PRAM normalized; next rejected access is stock platform interrupt hardware |
| `timer-005` | 15-second bound; timer IRQ/stock clock return counts grow 8 → 1,354, no unexpected IRQ/data abort |
| `timer-006` | 45-second bound; counts reach 4,738, same genuine stock corecrypto POST output |
| `platform-001` | Rejected reduced-tree diagnostic; stock fault at `0x802414f8`, address zero |
| `timer-007` | Final full-tree 10-second run; counts 23 → 1,002, matched stock returns, 15 observed current-thread changes, no unexpected IRQ/data abort |
| `platform-wait-capture-001` | Same staged guest, read-only samples at 10/30/58 seconds; all three frame chains resolve to the stock NVRAM proxy parser, timer counts reach 6,372 |
| `nvram-omit-001` | Identical staged kernel; only blank proxy omitted from the prior staged tree. Clears the parser loop and reaches stock IO/backlight/GPIO initialization, then a genuine Data Abort at absent Samsung GPIO physical address `0x83000000` |

`timer-007/report.json` records scheduler progress from original thread changes
plus continuing clock delivery/return, not from a banner or timer counter
alone. Its staged kernel SHA-256 is
`5b641dc844928ddb4d1706acf9dc60ebd0b12cdd4c860b1baa28f0c61a3845ec`;
staged tree SHA-256 is
`bb293b7f6e1c6063d8458d5dcc5631359aa12c2d7dc094fa3ee2ec65bc3b1624`.
UART is 618 bytes with SHA-256
`e48d38d6f9eb0aff8bf19dccb8e1c712ec35143943197e6405e54a625d9ee4dc`.
The original corecrypto integrity, AES, TDES, SHA, HMAC, ECDSA and DRBG POST
tests report success. These messages come from stock kernel initialization;
the original adapter contains no replacement banner or POST output.

The unchanged extended run emits no Darwin banner and reaches no stock BSD
root mount or launchd. The subsequent bounded stack capture identifies its
actual allocation loop in the NVRAM parser. The approved proxy omission clears
that loop without changing the kernel hooks; the new frontier is a real stock
`AppleS5L8920XGPIOIC` access to absent hardware. This trial prints the authentic
Darwin version **only in panic metadata**, which is not the normal startup
banner gate. The historical `nvram-omit-001/report.json` has an initial banner
classification false positive; it is preserved unchanged with a separate
`classification-correction.json` showing `authentic_darwin_banner=false` and
`kernel_version_in_panic_metadata=true`. No successful kernel or iOS boot,
launchd, root mount or guest reset is claimed.

## Reproduction and next bounded gates

Use the isolated runner and a fresh ignored output directory:

```sh
python scripts/run_ios6_10b500_qemu.py \
  --qemu vendor/qemu-ios/build-applehv-aarch64/qemu-system-aarch64 \
  --kernel work/next-ios-feasibility-20261007-001/B/iPhone2,1/kernel-decoded/Kernelcache.bin \
  --tree work/next-ios-feasibility-20261007-001/B/iPhone2,1/kernel-decoded/DeviceTree.bin \
  --dtb work/pinephone-arm64-probe-003/card-backup/sun50i-a64-pinephone-1.2.dtb \
  --out work/ios6-qemu-20261007-001/new-timer-trial \
  --phase timer --timeout 10
```

Creating the local QMP Unix socket requires execution outside the shell
sandbox on this host. That permission is for this isolated emulator process;
its command still has `-nic none`, no block device, and no physical access.
Twelve synthetic tests cover exact-hash rejection, segment/file/RAM bounds,
overlap, table/version geometry, evidence classification, ARM/Thumb binding
footprints, rejection of panic metadata as a startup banner, and guarded proxy
omission with preservation of unrelated raw records, padding and options. These pass with
`python -m unittest tests.test_ios6_10b500_qemu -v`. Shared `make test` and the
repository audit are coordinated by root; no separate subagent commit yet.

Next, adapt the proven legacy GPIO/platform contract for the actual modeled
hardware, with exact-build bindings and honest absence of unsupported devices.
The narrow study is complete; no speculative provider or additional broad
tree pruning was added. Preserve permission/signature failures as failures.
The next gate remains the original normal Darwin startup banner and stock
platform startup completing before adding storage.
Then bind a read-only HFSX root provider and test stock launchd; synthetic UID
key/keybag support is still a separate unresolved service, not inherited from
7E18. Clean guest reset needs its own callback plus stock shutdown evidence;
runner termination or a host QMP reset is not that acceptance test.

The complete unmodified root input was streamed into
`work/ios6-qemu-20261007-001/inputs-001/root-original.hfsx`, with receipt
`root-input-report.json`. Its SHA-256 is
`22af694e52ccb3f64649a6647af8c503c05301f35a97e74b948dec384c3d4d24` and
its complete partition is 1,420,832,768 bytes. The primary HFSX header reports
version 5 and 173,441 allocation blocks of 8,192 bytes. Their span is
1,420,828,672 bytes; the remaining 4,096-byte partition tail includes the
matching alternate header at partition end minus 1,024. The complete partition
is preserved, including that tail. It has not been attached to QEMU, mounted
or modified. No root or activation data is changed in this step. Keep the
original inputs and this passing entry evidence; retain only bounded new
traces and small adapter/register samples. The disk-free guard refuses new
runs at or below 100 GB free.
