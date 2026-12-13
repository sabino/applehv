# 7E18 USB controller ABI follow-up

Static inspection, updated 2026-10-05, following the [USB/Wi-Fi feasibility draft](7e18-usb-wifi-feasibility.md). The parent reports owner-accepted camera persistence/native halt and successful physical unpublished controller lifecycle probes. Those reports are distinct from the static evidence here: no phone, UART, device, process or media access was used for this follow-up. These observations do not establish enumeration, pairing, or service operation.

The input is the preserved `iPhone1,1_3.1.3_7E18` kernel, SHA-256 `f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`, and its existing Ghidra program `/kernel.independent.macho-f13200`. Read-only decompilation, xrefs and ARM disassembly were used. The controller vtables were also checked against the flat hardware-run kernel: base address point `0xc0483e38`, stock Synopsys device address point `0xc049a5fc`. The preserved kernel path is `work/iphone1,1-3.1.3-7E18-20261002-001/decoded/kernel.independent.macho`. These notes contain original descriptions and numeric ABI metadata, not Apple code. Instruction addresses are untagged; ARM targets are called as shown, Thumb targets require bit zero set. Raw instructions and symbol mode metadata take precedence over inferred decompiler signatures.

## Complete concrete-controller suffix

All 17 stock suffix targets below are **ARM**. Arguments exclude the controller receiver, which is first in `r0`; subsequent word arguments occupy `r1`–`r3`, then the stack. Boolean/byte arguments are significant in their low byte. Endpoint addresses include USB direction in bit 7. A return described as unused is not an error channel on which readiness may rely.

| Virtual offset | Stock target | Arguments after controller | Return and family caller meaning |
| --- | --- | --- | --- |
| `0x34c` | `0xc048cbc0` | Boolean connect | IOReturn: stock zero for a changed state, `0xe00002bc` when disabled or unchanged. Connect `0xc047f8d8` and disconnect `0xc0480db8` ignore it. Pull-up must remain off unless the original controller's own admission, capacity and cable predicates pass. |
| `0x350` | `0xc048c5e8` | OSString command, OSObject parameter | IOReturn, checked by gated property dispatcher `0xc0481864`. Stock-specific debug commands need no native implementation; unrecognized commands can return the base unsupported result. |
| `0x354` | `0xc0489aa0` | None | Boolean accessory-resistor cable state. Connect chooses normal/accessory configuration arrays and serial variant from it. Ordinary supported USB cable is false; this is not the general VBUS/cable query. |
| `0x358` | `0xc048987c` | Endpoint address, Boolean stall | Void. Gated wrapper `0xc047e060` resolves the virtual-member pair at `0xc04841f8`; GET/SET/CLEAR_FEATURE require actual endpoint halt state. |
| `0x35c` | `0xc048b92c` | Endpoint address | Void. Gated abort `0xc047e0c0` invokes it and itself returns zero. Detach the real queue before real cancellation callbacks; close admission/deactivate before a final drain. |
| `0x360` | `0xc048ae60` | Family request pointer, `0x30` bytes | IOReturn: zero accepts ownership, nonzero rejects immediately. Gated submit `0xc047e2fc` frees an immediately rejected request; accepted asynchronous requests are freed by family completion. |
| `0x364` | `0xc0489b54` | New address | IOReturn, tested before EP0 status submission in `0xc047fb28`. MUSB stages the address here; reset passes zero. |
| `0x368` | `0xc0488d3c` | New address | IOReturn, tested in `0xc0480d18` only after successful zero-length status completion. Stock target returns zero; MUSB applies its staged FADDR here. Reset also passes zero. |
| `0x36c` | `0xc048d5a4` | None | Signed speed: `-1` unavailable, `1` full speed, `2` high speed. Descriptor/activation paths test equality to 2; report negotiated capability, not VBUS presence alone. |
| `0x370` | `0xc048c8c8` | OSArray of configuration interfaces, writable byte array of endpoint IDs | IOReturn, **ignored** by function-registration completion `0xc0481de4`. There is no length argument: derive and cross-check every pipe occurrence before writing. Native capacity failure must also inhibit connection. |
| `0x374` | `0xc048c748` | OSArray of configuration interfaces | Void. SET_CONFIGURATION `0xc0480b9c` calls it before activation. Stock changes scheduling for ISO; original provider prepares only its previously validated finite FIFO plan. |
| `0x378` | `0xc048dc64` | Endpoint address, transfer type, MPS, interval | IOReturn, **ignored** by pipe activation `0xc047bb94`, which sets pipe state 1 before the call. Interval is the fifth total argument on the stack. Capacity/type rejection must happen before readiness; a late return alone cannot undo family activation. |
| `0x37c` | `0xc048d648` | Endpoint address | IOReturn, unused by pipe deactivation `0xc047bb50`. Family changes state `1 → 2`, aborts, calls this hook, then changes state to 0. Native resources must really quiesce. |
| `0x380` | `0xc048c728` | Byte power-demand code, word current value | Void, confirmed in OTG helper `0xc048e96c`. Family `0xc047f604` sends code 0 for normal nonnegative current demand; suspend handler `0xc047fa54` sends code 1. Preserve existing charging policy; this is not a USB-event dispatcher or new PMIC authority. |
| `0x384` | `0xc048d4fc` | Endpoint address | Boolean halt state. GET_STATUS `0xc047fd74` uses it to form the two-byte endpoint status; CLEAR_FEATURE also queries it. |
| `0x388` | `0xc0489980` | Endpoint address | Void. CLEAR_FEATURE resets toggle before clearing halt. Configuration reset reaches it through active pipe helper `0xc047b2f8`. Implement a real DATA0 reset. |
| `0x38c` | `0xc0489a20` | Byte USB test selector | Void. Status completion `0xc0480d18` invokes it only after successful status for TEST_MODE. Unsupported test requests must be stalled by original EP0 admission before the family acknowledges them. |

The base suffix contains pure-virtual entries in 15 of these slots: `___cxa_pure_virtual`, Thumb instruction address `0xc01633b4`, tagged pointer `0xc01633b5`. Its only defaults are `0x350 → 0xc047dfe8` (ARM, returns `0xe0000001`) and `0x38c → 0xc047e170` (ARM, logs an unimplemented operation). Supply an original concrete implementation for every suffix slot, including genuine unsupported handling; never execute the stock Synopsys implementations or retain a pure-virtual target.

Raw caller proof for the two readiness hazards: registration loads hook `0x370` at `0xc0481eec`, invokes it at `0xc0481f0c`, and continues without testing its result; activation wrapper `0xc047bb94` likewise does not test `0x378`'s result. The original provider needs one serialized validation/admission state consulted by connection and transfer/activation hooks. Errors and an inhibited pull-up must agree; neither fabricated registrations nor zero returns establish readiness.

## Non-isochronous requests and ownership

The family allocator/submit function is `0xc047e1b4`; the allocation size is `0x30` bytes. The allocator and both stock bulk completion paths agree on the following fields:

| Request byte offset | Meaning |
| --- | --- |
| `+0x00` | Endpoint address |
| `+0x04` | IOMemoryDescriptor pointer |
| `+0x0c` | Next request link |
| `+0x10` | Completion status |
| `+0x14` | Timeout |
| `+0x18` | Zero for the inspected non-isochronous allocation; the iso layout remains unsupported |
| `+0x19` | Synchronous ownership flag |
| `+0x1c` | Requested byte count |
| `+0x20` | Actual bytes transferred |
| `+0x24` | Completion target |
| `+0x28` | Completion function |
| `+0x2c` | Completion parameter |

Stock submit `0xc048ae60` prepares the descriptor through its virtual slot `0x9c` with direction argument zero and initializes actual count to zero. Preparation failure is returned before the request is queued. IN and OUT progress both add bytes to `+0x20`; it is not a residual count. The stock OUT completion path (`0xc048b9b4`) ends a short packet successfully even when actual count is less than requested count.

Completion path `0xc048b25c` synchronizes OUT descriptor contents through virtual slot `0x5c` (operation 1), then completes the descriptor through slot `0xa0` (direction zero). Family helper `0xc047e3c4` invokes `(target, parameter, status, actual_count)`. It frees asynchronous requests, using `0xc047e2e0` and size `0x30`; synchronous requests remain owned by the waiting family path. The adapter must not free either request a second time.

IN completion (`0xc048b574`) and OUT completion unlink the completed request and advance the queue before calling upper completion. Abort `0xc048b92c` detaches the entire non-isochronous queue before completing it with status `0xe0004050`, retaining any partial actual count. A callback can therefore submit a new request without the cancelled chain becoming live again. Successful enqueueing is not successful transfer.

PIO remains a reasonable first implementation: prepare/complete the original descriptor, perform bounded descriptor reads/writes, and complete once after real bus progress. The descriptor vtable symbol at `0xc01fc7d8` includes two ABI header words; its object address point is `0xc01fc7e0`. From that address point, length is virtual slot `0x80` (target `0xc01908b5`), readBytes is `0x8c` (`0xc0192d79`), and writeBytes is `0x90` (`0xc0192c95`). These tagged targets are Thumb. Both copy methods take descriptor, byte offset, buffer, count and return the actual copied count, which can be short. Validate length and require the full bounded packet copy before reporting bus progress; never assume the descriptor is one contiguous virtual buffer. Allowed memory ranges, timeout scheduling, and execution context still require explicit binding evidence before implementation.

### Callback and transfer-completion metadata

| Entry / field | Mode / arguments | Ownership and ordering |
| --- | --- | --- |
| Family allocation `0xc047e1b4` | ARM; controller, endpoint, descriptor, count in `r0`–`r3`; completion-triple pointer, actual-count output pointer, timeout on stack | Nonnull completion points to three words: target, callable function pointer, parameter. Null completion selects the family synchronous wake path. Request allocation itself does not add a descriptor retain. Preserve the function driver's descriptor lifetime through transfer and completion. |
| Concrete submit hook `0x360` | Original implementation; controller, request | Zero accepts the real queued request; nonzero rejects it without an upper callback. After accepting, schedule later real progress on the serialized workloop. **Do not call completion inline inside this hook.** |
| Gated submit `0xc047e2fc` | ARM; controller, pointer to family request/output frame | Reads request `+0x19` **after** hook `0x360` returns (`0xc047e32c/0xc047e330`). Async return leaves request owned until completion; sync path commandSleeps on the frame through controller gate `+0x50`, then reads status/actual and frees the request. Inline async completion would free this still-read request; inline sync wake can precede sleep. |
| Family completion `0xc047e3c4` | ARM; controller in `r0`, request in `r1`; void | Caller first publishes final status `+0x10` and actual count `+0x20`, detaches the queue entry, finishes descriptor operations, then enters this helper once. It BLX-calls the stored function pointer and frees the request iff `+0x19 == 0`. Do not access the request after this call. |
| Stored callback `request+0x28` | Preserve its existing ARM/Thumb interworking bit; `r0=target(+0x24)`, `r1=parameter(+0x2c)`, `r2=status(+0x10)`, `r3=actual(+0x20)` | Exact register loads at `0xc047e3dc`–`0xc047e3e8`, BLX at `0xc047e3ec`. No extra controller/request arguments. A callback can release descriptor state or submit again. Never strip/tag the supplied callback based on a guessed mode. |
| Synchronous wake callback `0xc047e12c` | ARM; same four-argument callback ABI | Updates the genuine frame/request status and actual result, then commandWakeups through gate slot `0x94`. Keep that gate/frame alive; the waiting family path, not the native adapter, frees the sync request. |
| Request free `0xc047e2e0` | ARM; request in `r0` | IOFree size `0x30`. This is the family cleanup entry, not a native backend free callback. |
| Stock hardware completion wrapper `0xc048b25c` | ARM; controller, request | Static evidence for descriptor order only: OUT synchronize `(operation 1, offset 0, requested count)`, descriptor complete `(direction 0)`, then family completion. Implement descriptor handling in the original backend; do not select a stock Synopsys routine as its completion implementation. |

Descriptor virtual slots are from its **actual runtime object**: synchronize `0x5c`, prepare `0x9c` with direction zero, complete `0xa0` with direction zero. The base IOMemoryDescriptor vtable's prepare/complete targets are pure-virtual; they are not callable implementation bindings. Runtime IOBufferMemoryDescriptor/subclass overrides must be valid. Complete only a successfully prepared descriptor, including cancellation; if a later submission check fails, balance preparation before returning the rejection. Failed preparation/immediate rejection leaves no queued request or completion ownership. Initialize native progress/actual count to zero before accepting; completion uses the measured count. Even stock zero-byte EP0 requests carry a valid control descriptor; reject a nonzero transfer with a null/short descriptor instead of dereferencing it or fabricating progress.

Native queue-empty and callback-active-zero are separate lifetime predicates. Remove a completed/cancelled entry and close admission before final aborts; retain reachable controller/loop/source state while callbacks execute. Successful asynchronous submit, a timer firing, elapsed time or a zero-byte software copy is not successful bus transfer. Timeout/reset/cable removal must deliver the real final status and retained actual count exactly once, with neither a second native request free nor synthetic upper callbacks.

## Upper event boundary

The hardware-specific suffix ends at virtual offset `0x38c`. Three following slots are stock family handlers, shared by the base controller and Synopsys subclass:

| Virtual offset | Family handler | Observed caller contract |
| --- | --- | --- |
| `0x390` | `0xc047fa54` | Suspend; forwards power demand through hardware hook `0x380` |
| `0x394` | `0xc0481fa0` | Bus reset; clears family address/configuration state, cancels EP0 IN, calls both address hooks with zero, and tears down the active configuration |
| `0x398` | `0xc047f9d4` | Resume; updates the family power demand |

The stock gated interrupt handler `0xc048d9d8` invokes these slots on reset/suspend/resume. Cable connection and disconnection instead enter family helpers `0xc047f8d8` and `0xc0480db8`; connection waits until configuration and function-driver registration are ready before requesting bus connection. The adapter should preserve this order rather than soft-connect an empty controller.

Hardware hook `0x380` is not the upper setup/reset dispatcher. Stock shim `0xc048c728` forwards a byte-sized code and parameter to OTG-core helper `0xc048e96c`, which schedules a thread call. Family callers show code zero for normal power demand and code one for suspend demand; current values are derived from configuration power. Its native replacement needs an explicit power-accounting policy, separate from MUSB bus-event delivery and the already bounded charging policy.

## EP0 and the deferred address

Stock EP0 receive handler `0xc048bc20` calls family control receiver `0xc0482030` with four arguments: controller, buffer, setup flag, received length. ARM instructions at `0xc048bd00`–`0xc048bd1c` explicitly put eight in the fourth argument for setup and the actual received count for an OUT data packet. The native path must supply a real eight-byte setup packet or a bounded real OUT payload on the same serialized family workloop.

The two address hooks are now distinguished:

| Virtual offset | Phase | MUSB requirement |
| --- | --- | --- |
| `0x364` | Before status; stock target `0xc0489b54` | Validate/stage the pending address; address zero on reset must clear current and pending state |
| `0x368` | After successful status; stock target `0xc0488d3c` returns zero | Apply MUSB FADDR only after the status handshake has completed |

Family SET_ADDRESS handler `0xc047fb28` invokes the first hook, then queues a zero-length EP0 IN status request. Completion `0xc0480d18` invokes the second hook only when status and actual count are both zero; failure stalls EP0. MUSB must not copy the Synopsys pre-status register write, because its address latch behavior differs.

Family control send `0xc047fc8c` submits the requested EP0 IN response. When the response is shorter than the host's requested length and ends on a 64-byte boundary, it explicitly queues a zero-length terminator. Preserve that explicit queue entry; do not synthesize an extra terminator for every multiple-of-packet transfer. A new setup packet also ends an outstanding family OUT-control transaction through the existing receiver.

The receiver copies eight bytes for SETUP without checking its length argument: the original ingress must require exactly eight received bytes before calling it. It also acknowledges device SET_FEATURE(TEST_MODE) before dispatching hook `0x38c` in the status completion; unsupported selectors cannot be rejected by a later void hook. Original EP0 admission must stall those real requests before forwarding them.

**A full-speed-only first scope needs an additional descriptor guard.** GET_DESCRIPTOR handler `0xc04800a8` (ARM) returns a Device Qualifier (type 6) without a capability check and generates Other Speed Configuration (type 7) by inverting whether hook `0x36c` returned 2. Returning speed 1 alone therefore still advertises high-speed support. A truthful full-speed-only backend must disable high-speed negotiation, return its actual full-speed state, and reject these unsupported descriptor requests at original EP0 ingress. Use real EP0 STALL, not an empty successful response; ordinary supported setup requests still go through `0xc0482030`. This requirement matches the primary [Arm USB descriptor contract](https://arm-software.github.io/MDK-Middleware/main/USB/USB_Concepts.html). Hook-only compatibility does not establish correct wire behavior.

## Configuration and finite resources

Stock endpoint activation `0xc048dc64` confirms the hardware hook arguments: controller, endpoint address, transfer type, maximum packet size, interval. Deactivation `0xc048d648` takes controller and endpoint address. Hook `0x370` traverses configuration interfaces and alternate-setting pipes, filling the endpoint ID array. Hook `0x374` also scans for isochronous pipes and changes stock scheduling/resource policy; it is not a complete hardware FIFO allocator.

A native adapter must validate all endpoint and FIFO assignments before permitting connection. The first scope is EP0 plus supported bulk/interrupt functions. Reject unsupported isochronous alternates and out-of-capacity configurations with real errors and a closed admission predicate. The stock plist alone does not prove wire descriptors or fit on A64; the preserved function implementations and accessors below establish the first bounded resource requirement.

### Family configuration and pipe accessors

All private family functions in this subsection are **ARM**. Borrowed arrays, interfaces, pipes and raw byte pointers remain valid only while their owning configuration/interface collections are retained and serialized; accessors add no caller retain.

| Object / operation | Address | Contract |
| --- | --- | --- |
| Configuration factory / constructor | `0xc047f0ac` / `0xc047f068` | Factory arguments are string-table description ID, attributes, MaxPower. Object size `0x1c`, metaclass `0xc0485144`, object vtable address point `0xc048427c`. Fields: `+8` description ID, `+0xc` owned endpoint-ID OSData, `+0x10` attributes, `+0x14` MaxPower, `+0x18` owned interface OSArray. Let the real family parser construct it. |
| Configuration interfaces / count / indexed interface | `0xc047eb50` / `0xc047eb40` / `0xc047eb30` | Borrowed interface array, count, borrowed indexed interface. Validate the count and nonnull results before walking. |
| Allocate configuration endpoint-ID bytes | `0xc047ebe0` | Allocates/stores OSData sized to the sum of **all** pipes in **all** alternate settings of **all** interfaces, zero-fills it, returns borrowed writable bytes. This mutates the configuration; do not use it as a read-only getter or repeat it merely to inspect capacity. |
| Apply endpoint IDs and speed | `0xc047eca8` | Arguments configuration, Boolean high-speed. Consumes `+0xc` bytes in interface → alternate → pipe order and calls pipe setter `0xc047b2ec`. No independent byte-length check; original assignment must fill every validated occurrence. |
| Configuration wire descriptor | `0xc047eeac` | Arguments configuration, output bytes, capacity, byte configuration value, Boolean high-speed, Boolean other-speed. Returns emitted length; requires at least 9 bytes, emits type 2 or 7. Nested builder `0xc047ac90` can emit a prefix when capacity is insufficient. Require a complete independently bounded descriptor and consistent `wTotalLength`, not merely a nonzero return. |
| Find endpoint owner | `0xc047eda8` | Arguments configuration, endpoint address, optional word alternate-setting output. Returns borrowed owning interface or null; searches assigned ID bytes. |
| Interface alternate / pipe counts | `0xc047a1c4` / `0xc047a25c` | Interface alternate count; pipe count takes byte alternate and returns zero for an absent alternate. Interface size `0x7c`, `+0x64` owns its alternate OSData array. Each alternate has class/subclass/protocol bytes at 0/1/2 and a retained pipe OSArray at `+4`. |
| Indexed pipe / total occurrences | `0xc047a1f0` / `0xc047a154` | Indexed pipe arguments interface, word pipe index, byte alternate; borrowed pipe or null. Total helper sums all alternate pipe counts. Reject overflow and unsupported alternates before byte truncation. |
| Interface class/subclass/protocol | `0xc047a00c` / `0xc047a060` / `0xc047a0b4` | Arguments interface, byte alternate. Return the respective byte; absent alternate produces `0xffffffff`. |
| Pipe direction / type / assigned address | `0xc047b2dc` / `0xc047b2e4` / `0xc047b2c4` | Word results: direction 0 OUT / 1 IN; type 0 control / 1 ISO / 2 bulk / 3 interrupt; address `0xffffffff` until assigned. Reject unexpected values rather than coercing them. |
| Pipe MPS for selected speed / current MPS | `0xc047b164` / `0xc047b2cc` | First arguments pipe, Boolean high-speed; clamps requested MPS to the table at `0xc04833e8`. Full-speed limits by type are `64,1023,64,64`; high-speed limits `64,1024,512,1024`. Type outside 0–3 returns zero. Current helper uses pipe speed field `+0x24`. |
| Pipe interval for selected speed / current interval | `0xc047b1a0` / `0xc047b2bc` | First arguments pipe, Boolean high-speed. High speed uses requested interval; full-speed bulk returns zero, interrupt/ISO convert the requested exponent from 125 µs units to milliseconds with a minimum of one. Bound the exponent before shifting; do not apply that conversion to arbitrary unsupported types. |
| Endpoint wire descriptor | `0xc047bbf0` | Arguments pipe, output bytes, capacity, assigned endpoint address, Boolean high-speed. Emits type 5, requires at least 7 bytes, obtains MPS/interval from the helpers, and includes any owned optional descriptor data. Count those optional bytes in total capacity. |

Pipe factory `0xc047bca4` produces a `0x38`-byte object: retained controller `+8`, requested MPS `+0xc`, direction `+0x10`, type `+0x14`, requested interval `+0x18`, synchronization/usage bits `+0x1c`, assigned endpoint address `+0x20`, high-speed flag `+0x24`, state `+0x28`, owned descriptor collections `+0x2c/+0x30/+0x34`. Family configuration free `0xc047eb58` releases its interface array and endpoint-ID data; pipe free `0xc047b218` releases the controller and its descriptor collections. Original validation reads this state; it does not allocate replacement stock pipes or alter their signed function-driver implementation.

OSData length `0xc015be8c` and bytes-no-copy `0xc015beb0` are **Thumb** accessors. Use the existing configuration's OSData after genuine registration, cross-check its length against the bounded occurrence sum, and retain the owner during use. Initial scope accepts exactly one alternate (number 0) per interface. The stock ID allocator's loop and family consumer have different indexing concerns across multiple alternates; their general reuse policy remains outside this first scope and is not labeled a stock bug.

### Actual PTP+Mux requirements

The preserved root is `work/iphone1,1-3.1.3-7E18-20261002-001/root-catalog/tree/SUNorthstarTwo7E18.iPhoneOS`. Its `usr/libexec/ptpd` is 157,792 bytes, SHA-256 `c86086b6038ff0b4e72cf39b442efb0b681576080e0e712c32341524bf506130`. Objective-C method metadata at file-image VA `0x237ac` identifies `setupDeviceInterface`, ARM entry `0xf238`; calls at `0xf344/0xf390/0xf3dc` create bulk OUT, bulk IN and interrupt IN respectively. All request MPS `0xffffffff`, interval 10, synchronization 0, alternate 0. The interface is class/subclass/protocol `06/01/01`. CommitConfiguration is reached at `0xf590`. These are unslid userland VAs, not kernel-call addresses.

Kernel AppleUSBDeviceMux start `0xc04ec694` (ARM) creates class/subclass/protocol `ff/fe/02` with bulk OUT then bulk IN, requested MPS `0xffffffff`, interval 0, synchronization 0, alternate 0. With a single resolved configuration whose Interfaces array is `PTP`, then `AppleUSBMux`, the configuration descriptor numbers them 0 and 1; dictionary publication order is not wire interface order.

| Function pipe, in endpoint-ID byte order | Full-speed MPS / wire interval | High-speed MPS / wire interval | One original proposed address |
| --- | --- | --- | --- |
| PTP bulk OUT | 64 / 0 | 512 / 10 | `0x01` |
| PTP bulk IN | 64 / 0 | 512 / 10 | `0x81` |
| PTP interrupt IN | 64 / 64 | **1024** / 10 | `0x82` |
| Mux bulk OUT | 64 / 0 | 512 / 0 | `0x02` |
| Mux bulk IN | 64 / 0 | 512 / 0 | `0x83` |

Thus the actual stock first scope needs two nonzero OUT and three nonzero IN directions, plus EP0. All five use alternate 0. PTP's interrupt period is 64 ms at either speed; its high-speed packet requirement is **1024, not 512**. The proposed addresses are a finite original allocation, not captured stock or PinePhone descriptors. Direction may distinguish the same endpoint number; each direction's FIFO must fit its MPS. Without optional descriptor additions, base lengths predict a 62-byte configuration (`9 + 2×9 + 5×7`); the acceptance gate must compare the real generated complete descriptor, including extras if present.

A first full-speed-only PIO plan keeps all five MPS values at 64 and uses the EP0 descriptor guard above. A high-speed plan instead needs a verified 1024-byte interrupt-IN FIFO. The selected single-buffer directions plus EP0 would require `4×512 + 1024 + 64 = 3136` bytes; keeping all ten default 512-byte direction FIFOs and enlarging one to 1024 would require 5696 bytes including EP0. These are resource calculations, not A64 measurements. Do not silently clamp the stock PTP pipe to 512 while advertising its 1024-byte descriptor.

The pinned Linux A33-compatible controller description provides five nonzero endpoint numbers, each with separate 512-byte IN/OUT FIFOs, plus EP0. Its `ram_bits=11` is interpreted by the core allocator as an 8 KiB total capacity; EP0 reserves 64 bytes. This is a documented resource model to validate on hardware, not a capacity read performed by this project. The A33 path also has no readable CONFIGDATA register, so an arbitrary read there must not become a capability claim. [Allwinner controller configuration](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c), [Core FIFO allocation](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/musb_core.c).

A64 PHY0 has a separate routing choice between MUSB and EHCI/OHCI. Peripheral bring-up must select MUSB, serialize the indexed register window, and select endpoint zero before clearing/applying FADDR. PHY routing, clock/reset ownership and rollback need their own bounded tests; no host VBUS drive or PMIC rail change is part of the first peripheral scope. [A64 PHY description](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/phy/allwinner/phy-sun4i-usb.c), [Allwinner reset handling](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/usb/musb/sunxi.c).

### Bounded initial description from real collections

Use stock OS collections, not fabricated object/vtable/retain layouts. Main-kernel bindings below are **Thumb**; the listed addresses exclude the callable low bit. Static factory signatures have no implicit receiver even where decompiler output incorrectly invents one.

| Operation | Instruction address | Checked contract |
| --- | --- | --- |
| OSDictionary::withCapacity | `0xc015d268` | Word capacity; returns newly owned dictionary or null. |
| OSArray::withCapacity | `0xc015b388` | Word capacity; returns newly owned array or null. |
| OSString::withCString | `0xc0164ae4` | NUL-terminated bounded ASCII input; copies it; returns newly owned string or null. Avoid the no-copy factory for transient buffers. |
| OSNumber::withNumber | `0xc01629c4` | Unsigned 64-bit value in `r0` low / `r1` high, bit count in `r2`; returns newly owned number or null. Use 16 bits for IDs and 8 bits for byte fields. |
| OSBoolean::withBoolean | `0xc015b544` | Boolean argument; returns the existing true/false singleton without a new owned reference. Parser compares DefaultConfiguration with the true singleton. |
| OSDictionary::setObject, C-string key | `0xc015cc2c` | Receiver, key, value; Boolean insertion result. Successful insertion retains the value; key is converted to an owned symbol internally. Virtual slot `0x90`. |
| OSArray::setObject, append | `0xc015ac6e` | Receiver, value; Boolean result. Successful insertion retains it (`0xc015afc4` performs insertion). Virtual slot `0x84`. |
| OSArray::getCount / getObject | `0xc015ac52` / `0xc015acf0` | Count / borrowed indexed object, virtual slots `0x58/0x9c`. |

Construct one root dictionary (bounded capacity 12), one configuration dictionary (capacity 5), a configuration array (capacity 1), and an interface-name array (capacity 2). Check every factory/insert; after a successful insertion release only the caller's newly owned child reference. On failure unwind only owned references through normal release. Keep OSBoolean singleton handling distinct. Finish the whole tree before insertion as `IOUSBDeviceDeviceConfiguration` and before publication; registry setProperty must succeed before dropping the root's caller reference. The registry then pins the pointer borrowed at controller `+0x58`, as established in the [publication/lifetime draft](7e18-usb-publication-abi.md).

The exact parser at `0xc0480e9c` (ARM) consumes this typed shape:

| Key / location | Real collection value | First bounded description |
| --- | --- | --- |
| Root vendorID / productID / deviceID | OSNumber, read as unsigned 16-bit | `0x05ac / 0x1290 / 0x0001`, the preserved iPhone1,1 host USB matching numbers. These protocol numbers do not authorize an Apple identity or activation-server connection. |
| Root deviceClass / deviceSubClass / deviceProtocol | OSNumber, byte; default 0 | Explicit zero, leaving classes on the two interfaces. |
| Root manufacturerString / productString | OSString | Original bounded labels such as `AppleHV Research` / `AppleHV PinePhone`. |
| Root serialNumber | OSString | Explicit existing synthetic research USB/lockdown identifier, bounded ASCII; prefer the legacy 40-hex-character form matching the synthetic lockdown UDID. Never derive it from MAC, IMEI, ICCID or a real device. |
| Root ConfigurationDescriptors | **OSArray**, not a selector OSString | One resolved configuration dictionary. The stock plist's `standardMuxPTPEthernet` string is a userland selector and is not valid here. |
| Configuration Description | OSString | Original bounded `PTP + Mux` label. |
| Configuration Interfaces | OSArray of OSString | Exactly `PTP`, then `AppleUSBMux`. |
| Configuration DefaultConfiguration | True OSBoolean singleton | Makes the single configuration value 1. |
| Configuration Attributes / MaxPower | OSNumber, byte | Explicit values consistent with the accepted charging budget; MaxPower units are 2 mA. Parser defaults are `0xc0 / 0xfa` (self-powered, 500 mA), not proof of actual draw or permission to change it. |

Keep strings small (labels at most 31 ASCII characters; synthetic serial at most 40); the family string generator `0xc047e9bc` supports language `0x0409` and serial construction adds an accessory `-R` variant. An explicit serial avoids its platform-MAC fallback. Host usbmuxd 1.1.1 reads the serial string as its device identity and specially rewrites a 24-character serial; preserving the existing synthetic 40-character legacy identity avoids that ambiguity. The host source also selects configuration 1 when the device advertises one configuration. These are host source contracts, not a tested connection. [Pinned usbmuxd USB implementation](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/1.1.1/src/usb.c).

Omit `AllowMultipleCreates` entirely: presence of that key bypasses the existing-configuration guard regardless of a false value. Omit accessory, ISO/audio, HID and Ethernet functions from this first description. Do not change global hw.machine/hw.model or signed text; configd keeps `iPhone1,1`. Its ordinary serialized SetDeviceDescription cannot replace a pinned initial dictionary: pointer mismatch returns zero without doing so (`0xc0480eb8`–`0xc0480ec8`, ARM).

Publication helper `0xc047e408` ignores the parser's error return, so verify real postconditions while disconnected: retained DeviceDescription is the original tree; normal config array `+0xfc` has one configuration; accessory array `+0x100` is empty; retained interface array `+0x10c` has two genuine interfaces; pending dictionary `+0x108` remains until stock PTP and Mux really register, then is released/zeroed. Require their observed alternate counts to be one, pipe counts three/two, the endpoint-ID OSData length five, and complete valid wire descriptors. Only then may the original capacity/admission flag enable actual bus connection.

## Smallest implementable subset and remaining gates

The suffix and accessor ABI is now sufficient to implement an original concrete provider for EP0 plus the five full-speed PTP+Mux pipes using finite queues and real PIO/descriptor progress. Supply all 17 hooks, retain the stock family/function drivers, and reject unsupported setup/type/alternate/capacity cases before family acknowledgment/readiness. The minimal next gate is a **disconnected** single resolved synthetic-description publication that demonstrates genuine PTP/Mux matching, pending-function completion, five honest assignments and complete generated descriptors without Synopsys/IIC/S5L MMIO. Follow it with bounded A64 clock/reset/PHY, indexed-register, cable/speed and interrupt-delivery tests before enabling the pull-up.

Whole published-controller disposal still has the child event-source/retained-loop ownership blockers recorded in the [publication/lifetime draft](7e18-usb-publication-abi.md): stock user-client gate `+0x7c`, Mux timer `+0xc4`, real open-client close, asynchronous stop/detach and callback drain. No accessor or descriptor result closes those gates. Keep the controller, family gate/string table and loop alive on a failed drain/removal; do not force free, invent callbacks, call inherited base stop blindly, or treat DestroyDevice's return as detached clients. Native hardware IRQ/timer ownership, timeout execution and sleep/shutdown behavior also require their own implementation/runtime checks.

Hardware acceptance remains real enumeration, ten reset/replug cycles, ProductVersion 3.1.3, sustained syslog, and AFC retrieval of an accepted camera JPEG with matching hash. Ordinary host pairing and signed guest userland remain intact; the separate stock screenshotr service gap is described in the feasibility draft. This follow-up changed only this documentation draft and did not implement, stage, boot, pair or access hardware.

## Laptop preflight

Read-only laptop checks found `ideviceinfo`, `idevicepair`, `idevicesyslog`, `idevicescreenshot`, `ifuse`, `usbmuxd` and `lsusb`. Reported versions are libimobiledevice 1.4.0 and usbmuxd 1.1.1; ideviceinfo links OpenSSL 3. Existing udev rules cover stock Apple USB identification and grant the owner's bounded Jumpdrive LUN access. No native USB session or pairing was attempted.

The primary libimobiledevice 1.4.0 source explicitly selects TLS 1.0 for older device versions and applies compatibility settings within its device connection context. This makes the installed client a reasonable first trial; it does not prove that 7E18 pairing/session setup succeeds. Keep host-wide TLS settings unchanged, and record the real negotiated protocol and error if a later isolated compatible client is needed. [Versioned client implementation](https://raw.githubusercontent.com/libimobiledevice/libimobiledevice/1.4.0/src/idevice.c).
