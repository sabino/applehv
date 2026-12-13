# 10B500 GPIO frontier: retain a real contract or omit its consumers coherently

Date: 2026-10-07. Scope: static inspection of the original iPhone2,1 iOS 6.1.6
kernel and retained QEMU evidence. No new guest run, staged tree, source hook,
phone access, or device-model change was made for this study.

Removing only `/arm-io/gpio` is invalid for the current handoff. It leaves
58 references to that node, including nine interrupt parents. The stock
interrupt mapper dereferences a null controller when such a parent cannot be
resolved. Keeping the node but disabling only its driver also leaves consumers
waiting for an interrupt controller that never registers. Do not run either as
the next candidate.

For the retained stock GPIO consumers, an original native GPIO/interrupt
adapter is necessary. The current input backend supplies bounded polling and
reset operations, not that controller ABI. A future minimal headless handoff
could admit a smaller set of providers and omit absent hardware together with
all its dependencies, but that is a separate design and is not proven by this
study. It must not report absent hardware as initialized. Broad tree pruning
remains parked.

## Evidence and limits

The observed frontier is the unchanged kernel from the single NVRAM omission
trial recorded in [the platform wait study](10b500-platform-wait.md). Its UART
reports the GPIO mapping and then a real DataAbort: PC `0x807887ba`, virtual
address `0xc4fad000`, DFSR `8`. QEMU rejects the corresponding four-byte read at
physical `0x83000000`. Normal Darwin startup banner, completed platform
initialization, BSD, root mount and launchd remain unaccepted. The version in
panic metadata is recorded separately from a normal startup banner.

| Input / inspected range | Bytes | SHA-256 |
| --- | ---: | --- |
| Original decoded `Kernelcache.bin` | 11,821,056 | `ec4787ac012567f9c10ba2d5ab611058545bce7e17cd95ef310eba94bfca9b78` |
| Original archived device tree | 57,856 | `6608eba10d4a1086a4d3f5d299b8b9582bcb27262206152ea4029ca1a25718ad` |
| Unmodified prelinked `AppleS5L8920X` slice | 53,248 | `36b6e434327b4ab66624729f54b8ca7f85c831f67371ca683fca2d66bdd2fd19` |
| GPIO object vtable, `0x8078d758`, 900 bytes | 900 | `6f91d93e03e0023256fb03e75b306f09bc78d791de49f7c80b4f5677222394c5` |
| GPIO start footprint, `0x8078804c..0x807882a0`, including alignment nop | 596 | `ab113a03e6bb1f889fa9527f6892fc253ea17a7794f1008835181ce738b609ac` |

Original bytes, focused private disassembly and receipts remain under ignored
`work/ios6-qemu-20261007-001/gpio-static-001/`. The extracted slice starts at
kernel VA `0x80787000`, source file offset `7,626,752`; it is not reconstructed
Apple source. Addresses below resolve either to exported kernel symbols or to
the independently traced GPIO class. Other stripped addresses retain a
behavioral label, not an invented symbol name.

The hypothetical one-node omission was evaluated only in memory. No candidate
tree was written or booted. The reference checker finds zero missing original
targets and 58 newly missing targets. Its whole-tree structural result is
false even for the original because `/arm-io/i2c0/mikey` has an eight-byte
`interrupt-parent` outside that checker's one-word assumption; this is not
evidence that the archived tree is corrupt.

## Exact-build GPIO start and ABI

Original prelink metadata identifies bundle
`com.apple.driver.AppleS5L8920X`, version `1.0.0d1`, personality/class
`AppleS5L8920XGPIOIC`, provider `AppleARMIODevice`, and
`IONameMatch = gpio,s5l8920x`. The meta constructor establishes an
`IOInterruptController` subclass with a 128-byte object. Its concrete Thumb
constructor is `0x80787f19`; start is `0x8078804d`.

The stock start lifecycle is:

1. Call the base start and obtain `#interrupt-groups`, `#gpio-ports` and the
   `InterruptControllerName` symbol from the provider. The archived values are
   seven interrupt groups and 46 GPIO ports.
2. Map provider memory index zero and store its virtual address at object
   `+0x64`. The tree's ARMIO range resolves its `reg` to Samsung GPIO physical
   `0x83000000`, size `0x1000`.
3. Allocate 224 interrupt vectors of 32 bytes each, their locks, a controller
   lock and a 736-byte configuration shadow. The stock register scan covers
   368 configuration words (eight per port).
4. Register the platform-function handler and call `registerService(2)`.
   This service publication is distinct from interrupt-controller publication.
5. Read each configuration word, set bit `0x10`, save the low 16 bits in the
   shadow and write it back. The actual run faults on the **first read** here.
6. Clear seven status words beginning at offset `0x800`; install and enable
   provider interrupt source zero; finally call the platform expert's
   `registerInterruptController` with the controller-name symbol.

Consequently, bypassing a register read or returning successful start would
leave vector, function and parent-interrupt ownership unproven. The final
interrupt-controller registration has not been reached in the retained run.

Offsets below are relative to the object's installed vptr `0x8078d758`.
The start slot is **`0x160`**. A superclass call using the raw C++ `__ZTV`
symbol at `+0x168` includes vtable metadata and must not be confused with an
object-vptr offset.

| Object-vptr offset | Thumb entry / exported base entry | Contract |
| --- | --- | --- |
| `0x160` | `0x8078804d` | start |
| `0x1e0` | `0x807882c1` | symbol-based platform-function dispatch |
| `0x338`, `0x33c` | `0x802695b1`, `0x8026988d` | base register / unregister interrupt |
| `0x340` | `0x80788439` | get interrupt type from two-word source specifier |
| `0x344`, `0x348`, `0x34c` | `0x80269949`, `0x802699b1`, `0x802699ed` | base enable / disable / cause interrupt |
| `0x350`, `0x354` | `0x80788479`, `0x80788481` | obtain handler / handle parent interrupt |
| `0x358`, `0x35c` | `0x8078857d`, `0x80788581` | not shareable / initialize vector |
| `0x360`, `0x36c` | `0x80269a2d`, `0x80269a39` | base vector type / cause vector |
| `0x364`, `0x368` | `0x8078861d`, `0x8078866d` | hard mask / enable vector |
| `0x370`, `0x374` | `0x807887b9`, `0x807887c1` | mapped register read / write |
| `0x378`, `0x37c`, `0x380` | `0x807886c1`, `0x8078877d`, `0x80788791` | GPIO operation dispatcher / write / read; behavioral labels |

The two-word interrupt specifier stores a vector and mode flags. The GPIO type
method uses mode bit zero, returning type zero when mode bit two is set.
The handler scans group status, selects pending vectors, respects vector
disable/registration state, dispatches each registered action and acknowledges
status according to the shadow mode. These details matter for edge/level
ownership; a callback counter alone would not prove the ABI.

Platform-function dispatch verifies an `OSData` operation word `0x4750494f`
and at least 16 bytes before constructing a 44-byte GPIO-function object. The
49 archived function records use that same operation tag and Samsung pin
encodings. They are not PinePhone pin numbers. Quiesce/active dispatch also
restores configuration and clears interrupt status. The first function-symbol
identity and the complete operation-mode semantics remain unresolved; no
adapter should claim those methods until the intended subset is traced.

## Why either shortcut stalls or faults

The archived GPIO handle has raw bytes `00 00 00 0e`. Private tooling compares
raw words consistently; its little-endian host integer `0x0e000000` is not a
different controller handle.

Exported `IODTMapInterrupts` at `0x80241d28` calls the stock mapper at
`0x80241344`. For an explicit interrupt parent it searches the phandle array.
If no target is found, instruction `0x802414a4` sets the controller pointer to
zero; control reaches an unchecked load at **`0x802414f8`**. This is the same
PC observed in the earlier parked reduced-tree attempt. Removing only the
GPIO node leaves nine opportunities to take that exact missing-parent branch.

If the node remains and matching alone is disabled, the parent handle can
resolve, but exported `IOPlatformExpert::lookUpInterruptController` at
`0x80264284` sleeps at `0x802642ae` until its named controller appears in the
dictionary. Its retry loop spans `0x802642aa..0x802642c4`. Returning a dummy
controller or declaring initialized hardware would conceal the missing
contract.

This is also consistent with the public IOKit service interface: interrupt
registration resolves a named controller through the platform expert and
delegates to it. That public source is a supporting reference, not the exact
mobile binary used for the addresses above.
[Apple XNU 2050.48.11 IOService.cpp](https://raw.githubusercontent.com/apple-oss-distributions/xnu/xnu-2050.48.11/iokit/Kernel/IOService.cpp)

## Stock consumers and the kernel-core boundary

Original tree plus original prelink personalities identify these nine direct
interrupt-parent consumers. A personality match is static eligibility, not
proof that its start completed or that every entry is required before BSD.

| Node | Stock class / bundle | Dependency relevant to this gate |
| --- | --- | --- |
| `spi1/multi-touch` | `AppleMultitouchN1SPI` / `AppleMultitouchSPIN1F54` | N1/N88 touch IRQ and reset functions |
| `spi2` | `AppleS5L8920XBasebandSPIController` / `BasebandSPI` | baseband SPI IRQ and handshake pins |
| `i2c0/accelerometer` | `AppleLIS302DL` / `AppleEmbeddedAccelerometer` | sensor IRQ |
| `i2c0/compass` | `AppleAKM8973S` / `AppleEmbeddedCompass` | sensor IRQ |
| `i2c0/pmu` | `AppleD1755PMU` | PMU IRQ; its metadata also supplies PMU RTC, power-source and watchdog services |
| `i2c2/als` | `AppleTSL2561` / `AppleEmbeddedLightSensor` | light-sensor IRQ |
| `mipi-dsim/lcd` | `ApplePinotLCD` | LCD IRQ and reset |
| root `buttons` | `AppleM68Buttons` | five interrupt sources and button functions |
| root `baseband` | `AppleBasebandN88` | baseband IRQ and radio-control functions |

The other 49 references are GPIO platform functions on 24 client nodes:
I2C SDA/SCL, SPI chip-select/handshake, UART transmit/RTS, SDIO reset/wake,
camera shutdown/clock, LCD reset, audio and radio pins, among others. This
study does not treat the absent Apple baseband or other peripherals as present.

The current original UART adapter polls A64 UART directly, and the proven
timer path uses native GIC PPI 30; neither needs this Samsung GPIO controller.
CPU0's archived idle/power functions refer elsewhere. `StartIOKit` creates
and publishes the platform root asynchronously; GPIO is the first peripheral
MMIO frontier actually observed after removing the invalid zero NVRAM proxy.
The PMU-to-RTC service is a likely later platform/calendar contract, but the
stock pre-BSD dependency and its first waiter have not been established.
GPIO publication alone is not a promise of a normal banner or launchd.

## Carryover from 7E18 and 4A102

The shared [A64 PIO module](../../platform/native/pinephone-xnu-input/a64_pio.c)
accepts only PH4 input polling and PH11 reset output, preserves unrelated
fields and verifies writes. It does not implement EINT or an IOKit interrupt
controller. Its narrow error, readback and pin-ownership rules carry over.

The [button backend](../../platform/native/pinephone-xnu-input/native_buttons.c)
replaces the legacy button startup/initial-state GPIO queries with PMIC PEK
and LRADC polling while preserving stock HID delivery. Existing touch adapters
publish complete Goodix frames into the stock event source through exact-build
SPI bindings. These are owned device adapters; they do not demonstrate a
working generic Samsung GPIO controller. 10B500 has N1/N88 touch rather than
7E18's N82 binding or the 4A102 Z2 binding, so its event-source and transport
ABI need independent inspection.

The retained 7E18 eMMC production tree is a 16-node minimal hardware handoff
with no GPIO node and no button/touch GPIO interrupt or pin properties
(`iphone313-emmc-production2/device-tree.bin`, SHA-256
`1752a51fd26ecfcfb6c768b13007b41d20d61550ba2877ad5d6df51063e59439`).
It works with its original native adapters, not by deleting a provider from
the complete 10B500 tree. Its optional CPU-function references also exceed
the new checker's assumptions; it is not a structural template for 10B500.

The prepared 4A102 daily trees still contain legacy GPIO/VIC nodes and
functions. Their node presence is not proof that an A64 GPIO provider exists.
This study verifies shared button/touch behavior and retained tree metadata,
not every historical hook in those profiles. The
[native IRQ registration adapter](../47-pinephone-native-irq-registration.md)
preserves native CPU callback ownership when stock platform code installs a
legacy tuple; it explicitly leaves generic peripheral dispatch unfinished.
That ownership pattern can be reused after checking 10B500 CPU bindings.

The inspected current QEMU PinePhone PIO source has bounded PB/PC/PD/PF/PH
mux/data/drive/pull words and a real modeled external Goodix PH4 input.
Unsupported words return `MEMTX_ERROR`. It does **not** supply PIO EINT
registers or an EINT-to-GIC dispatch path. Receipt
`qemu-pio-contract.json` pins current source SHA-256
`9b4073f73fbc8f1ae0d6518d09d43d61af981a92c089b05f10529cf7ed1f9c4e`;
this is source inspection, not a new model build or run.

## Concrete next gate

Do not add a successful-start shim, intercept Samsung MMIO as success, or run
the one-node omission. For a retained-client path, design one original native
GPIO interrupt adapter with an explicit list of real board signals, mapped
A64 PIO registers, trigger modes and parent GIC ownership. Admit only clients
that have an implemented device backend; unsupported Samsung function records
must fail without being published as usable GPIO services. A wholesale
translation of all 49 Apple board functions is not justified.

Before guest execution, establish the smallest intended client and complete
its function-symbol/operation contract. Test vector bounds, duplicate
registration, mask/unmask, edge versus level acknowledgement, teardown,
allocation/map failure, unsupported pins/functions, preservation of unrelated
PIO state and callback ownership. A QEMU IRQ acceptance test also needs a
separately reviewed narrow A64 EINT model; the existing polling-only PIO model
cannot prove this controller. No code or run for that extension is authorized
by this read-only study.

The first runtime acceptance is a genuine modeled input edge reaching the
stock registered callback exactly as its trigger mode requires, with no
Samsung MMIO accesses and no unimplemented client declared ready. Afterwards,
measure normal startup banner and platform progress as separate milestones.
The eventual read-only root mount/launchd gate additionally needs real storage
and calendar contracts. If a smaller headless provider set is chosen instead,
it needs an explicit dependency inventory and absence branches for every
omitted client before another candidate; this report does not authorize or
prove that alternative.
