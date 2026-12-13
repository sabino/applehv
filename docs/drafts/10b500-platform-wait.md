# 10B500 QEMU: NVRAM parser loop and the GPIO frontier

7 October 2026, AHV-058. The apparent stock platform wait is an endless parser
loop over the archived all-zero NVRAM proxy. A single guarded omission clears
it and exposes a real stock Samsung GPIO Data Abort. This is QEMU-only partial
progress, not a successful kernel, launchd or iOS boot. No phone, disk,
network, service, activation, signature or FairPlay operation was performed.

## Unchanged guest capture

One bounded read-only capture reused `timer-007` without guest modifications.
At 10, 30 and 58 seconds it paused QEMU briefly for registers and bounded
memory reads, then resumed. The immutable input kernel and tree are the
preserved iPhone2,1 6.1.6/10B500 files from the
[entry study](10b500-qemu-progress.md).

| Unchanged loaded artifact | SHA-256 |
| --- | --- |
| Staged kernel | `5b641dc844928ddb4d1706acf9dc60ebd0b12cdd4c860b1baa28f0c61a3845ec` |
| Staged Apple tree | `bb293b7f6e1c6063d8458d5dcc5631359aa12c2d7dc094fa3ee2ec65bc3b1624` |
| Adapter data image | `de2f256064a0af797747c2b97505dc0b9f3df0de4f489eac731c23ae9ca9cc31` |
| Initializer image | `bd61300e78f8dac194e15ef60ba6621dd857a9aad895b4bad4cfd4e96fa66396` |

The script and capture are retained privately at
`work/ios6-qemu-20261007-001/capture_platform_wait.py` and
`platform-wait-capture-001/`. Its limits were 60 seconds, 8 MiB trace, 512 bytes
per stack/frame read, 2 KiB per last-observed current-thread read, and a 4 KiB
adapter-state read. Virtual reads required aligned addresses inside
`0x80000000..0xe0000000`. The existing 100 GB free-space floor remained active.
There was no block device or network device. All guest input hashes were
reverified unchanged after the run.

| Sample time | Timer IRQs | Stock clock returns | Observed current-thread changes |
| --- | ---: | ---: | ---: |
| 10.020 s | 1,014 | 1,014 | 19 |
| 30.016 s | 3,246 | 3,246 | 21 |
| 58.027 s | 6,372 | 6,372 | 21 |

No unexpected IRQ was recorded. The adapter's last-observed current-thread
pointer was `0xc047a2a0`; this instrumentation reads thread identity and does
not alter scheduling. UART remained the same 618-byte stock corecrypto POST
output, SHA-256
`e48d38d6f9eb0aff8bf19dccb8e1c712ec35143943197e6405e54a625d9ee4dc`.
The bounded trace is 7,588,326 bytes, SHA-256
`8e52035b301f9352a7fcf3a59bac81ab1b017bde0c197d6e18176a8b024da371`.

## Frame-chain and actual firmware proof

The three independent R7 frame chains all reach the same stock parser and
platform-start chain. The 10-second sample starts at R7 `0xcb14bdf8`; the
30/58-second samples add dictionary/object routines above that frame. These
are captured return addresses, not inferred function names from nearby
strings. The names below are tied to exported symbols where available and to
focused control flow otherwise.

| Captured LR / resolved caller | Evidence |
| --- | --- |
| `0x802673c5` or `0x802673d5` | Inside the NVRAM partition parser starting at `0x80267298`; repeated dictionary/number construction |
| `0x8026721d` | Return from the parser call in the chosen-property loader starting at `0x802671a4` |
| `0x80267197` | Return from that loader during NVRAM initialization |
| `0x802651f9` | `IODTPlatformExpert::processTopLevel`, exported start `0x80265158` |
| `0x802650a3` | `IODTPlatformExpert::configure`, exported start `0x80265080` |
| `0x80264033` | `IOPlatformExpert::start`, exported start `0x80263f18` |
| `0x804b0321` | Prelinked platform start call site; no unsupported symbol attribution |
| `0x80249b47` | `IOService::startCandidate`, exported start `0x80249ad4` |
| `0x802497c3` | `IOService::probeCandidates`, exported start `0x8024923c` |
| `0x8024a299` | `IOService::doServiceMatch`, exported start `0x8024a140` |

The loader resolves `/chosen` via the string at `0x802b448f`, then reads
`nvram-proxy-data` via the string at `0x802b45e4`. The instruction sequence at
`0x802671fa..0x8026720c` copies the property's bytes into the NVRAM instance's
buffer; the call at `0x8026721a` enters the parser through the measured virtual
slot. The source tree contains exactly 8,192 zero proxy bytes. A live read of
the parser buffer itself was not captured: its content is established from
that exact source property and copy path, plus the actual parser frame chains.

In the parser, `0x802672f2` reads the 16-bit partition length at current offset
plus two; `0x802672fa` scales it by 16. `0x802673fa..0x80267402` adds that length
to the offset and loops while the offset is below `0x2000`. Zero never advances
the offset. The unknown-partition branch repeatedly builds numbers and
dictionary entries, matching all three allocation stacks. A 30-second RTC
wait cannot explain this observed loop. The unnamed routines are not labelled
as nearby exported destructors: those nearest-symbol labels are misleading.

Focused disassembly, serialized kext metadata, raw frame chains and tree
properties remain in ignored `platform-wait-capture-001/*-private.txt`; no
Apple instructions, binaries or memory captures are committed.

## Guarded omission and one trial

Root approved using the original missing-property branch, rather than
inventing NVRAM contents or changing the kernel parser. The new helper first
requires the original tree SHA-256
`6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad`,
the expected root, exactly one `chosen` and `options` node, and an unambiguous
proxy equal to 8,192 zero bytes. Only that raw property record is removed;
the parent property count is updated. Unrelated records, padding and the
entire `options` node remain unchanged. The archived tree stays immutable.

Stock `0x802671dc` branches to `0x80267222` when the proxy property is absent.
That avoids the parser and continues its existing release/cleanup path. It
does not claim a working NVRAM provider. The runner applies this guard before
its already accepted absent-PRAM and measured-frequency normalization.

The single `nvram-omit-001` trial has the same staged kernel hash as the
unchanged capture. The new staged tree SHA-256 is
`e77b8547ef362b779cf41b9bcd44f35a70a5c1d2b630322ea743cf6a0bc950cc`.
There were no additional console, timer or stock-kernel changes. Stock UART
now reaches `AppleS5L8920XIO::start`, `AppleARMBacklight::start`, then
`AppleS5L8920XGPIOIC::start`. It also reports that `AppleRawIOAddressSpace`
could not be allocated; this remains unaddressed evidence, not a fake success.

The stock GPIO provider then faults at PC `0x807887ba`, a real register load.
Its VA is `0xc4fad000`, DFSR `0x8`, and QEMU independently records a rejected
four-byte read at physical `0x83000000`. The original tree's `arm-io/gpio`
node has compatible `gpio,s5l8920x` and relative register address `0x03000000`;
the bus ranges translate it to `0x83000000`. The actual prelink personality
is `AppleS5L8920XGPIOIC`, provider `AppleARMIODevice`, IONameMatch
`gpio,s5l8920x`, in `com.apple.driver.AppleS5L8920X` version `1.0.0d1`, loaded
at `0x80787000`. That Samsung controller does not exist in the A64 QEMU
contract. Stock XNU prints a Data Abort panic; no access or failure is masked.

The runner stopped at the first guest fault after approximately two seconds,
with matched timer/clock-return counts reaching 110 and five observed thread
changes. UART is 2,103 bytes, SHA-256
`57c5ffb9a5a140453b4bb713cabb31a1542ef98b652ad5acc06ab89eee2f0db5`;
trace is 6,529,094 bytes, SHA-256
`f0e9dd048c11fa42f88ef33404e5a4760cf2c8633e7d8d5a8e95bf4294386763`.

## Evidence classification and next gate

The authentic Darwin version appears only after stock panic, prefixed
`Kernel version:`. This is panic metadata, not the normal startup banner.
The original report's initial `authentic_darwin_banner=true` is a classifier
false positive, preserved as historical evidence. Its SHA-256 is
`518d5af33bea4b657db569b278fb951510ebcf43dddb00779e4fae4a6973724f`.
The separate `nvram-omit-001/classification-correction.json` reclassifies the
same retained UART/trace with no new guest execution:
`authentic_darwin_banner=false`, `kernel_version_in_panic_metadata=true`.
Future reports require a standalone matching version line before the first
stock panic marker. Synthetic fixtures reject both metadata-only output and
a version line after panic; a genuine earlier startup line remains distinct.

All 12 focused tests pass, including wrong-hash/nonzero/wrong-width/ambiguous
proxy rejection and byte-for-byte preservation of nonzero padding and
options. Shared tests and audit are coordinated by root at integration.

The smallest newly proven missing contract is legacy GPIO/platform admission
and its interrupt hierarchy: bind original code to actual modeled A64
hardware, or advertise honest absence where stock callers permit it. Do not
fake Samsung register responses or suppress the Data Abort. Determining the
exact dependent-provider calls is a read-only prerequisite to that next
candidate. Broad tree pruning remains parked. No further guest run was made.
Normal platform startup/banner, clean guest reset, read-only HFSX root mount
and stock launchd are all still unaccepted gates. Disk free space at handoff
was 207,778,144,256 bytes, above the 100 GB floor.
