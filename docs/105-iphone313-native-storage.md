# 105. iPhone OS 3.1.3: shared native storage and AES bindings

**Stage 1 passed on 2 October 2026.** The adapted 7E18 kernel
selects `disk0s1`, mounts the new isolated HFSX root read-only, and enters
PID 1's original dyld code in partial PinePhone QEMU at 2.516 seconds.
Six kernel NIST CBC cases and seven IOAES service cases pass. The bounded
run stops after those observations at 2.888 seconds, preserving the complete
logical-disk hash. The rebuilt 1.1.4 regression also passes startup, AES and
clean reboot. No 3.1.3 SpringBoard or physical execution is
established. The [compact record](../validation/pinephone-iphone313-storage-2026-10-02.json)
records the exact source, runtime and storage evidence.

This work continues [the kernel-entry and root-wait milestone](104-iphone-3.1.3-qemu-entry.md)
under AHV-033. This accepts the read-only root mount and actual launchd/dyld
userspace entry, the exercised shared storage/AES interfaces, and the final
source's 1.1.4 regression. The first
3.1.3 SWP scan and subsequent headless SpringBoard work have not started.

## One binding table and shared implementations

The [native binding table](../specs/guest/native-bindings.json) records
reviewed 4A102 and 7E18 storage/AES layouts and kernel entry addresses.
[Selection](../applehv/native_bindings.py) requires the exact original
kernel SHA-256. An optional build name must agree with that hash; unknown
content and conflicting names are rejected. The table distinguishes ARM
functions, Thumb functions, aligned data addresses and absent optional
registration APIs. These are ABI facts, not executable Apple code.

Each public builder generates the legacy layout from that same table.
The original storage and AES bootstrap entry points and binding structures
remain available for existing 4A102 integrations. New integrations pass the
hash-selected layout to `bootstrap_with_layout`; both versions execute the
same [storage nub](../platform/native/pinephone-xnu-storage/nub.c) and
[AES service](../platform/native/pinephone-xnu-crypto/service.c).

| Layout fact | 1.1.4 / 4A102 | 3.1.3 / 7E18 |
| --- | --- | --- |
| Storage object bytes | `0x54` | `0x54` |
| Storage inherited table bytes | `0x3ac` | `0x3b8` |
| AES object bytes | `0xa0` | `0xac` |
| AES inherited table bytes | `0x374` | `0x374` |
| Common destructor / deleting-destructor slots | `0x08 / 0x0c` | `0x00 / 0x04` |
| Common `getMetaClass` slot | `0x24` | `0x1c` |
| Meta table bytes / allocation slot | `0x50 / 0x4c` | `0x48 / 0x44` |
| AES maximum-byte field | `0x78` | `0x7c` |
| Configurable AES physical-alignment field | absent | `0x70` |
| Descriptor read / write / release slots | `0x90 / 0x94 / 0x1c` | `0x8c / 0x90 / 0x14` |

The bounded layout helpers validate extents, aligned distinct slots and
Thumb override pointers before changing either destination table. They copy
only each declared inherited extent and replace the named adapter methods.
The three added 7E18 storage tail methods therefore retain their original
implementations. Both versions continue to override maximum read/write
transfer methods with the existing 64 KiB limit. The transport, FIFO,
backpressure, completion bridge, write ordering and copy-on-write policy
are unchanged by the layout generalization.

AES command fields are accessed through fourteen reviewed offsets rather
than a version-specific C struct. The current two builds have the same
72-byte command extent and field offsets; the synthetic fixture also moves
fields to check that access follows the supplied layout. The original CBC
adapter and its explicit-key policy are unchanged. UID/GID fused-key
selectors remain unsupported, with an error and unchanged output.

The newly reachable 7E18 submission path also reads a physical-alignment
field that its subclass must initialize. Leaving it zero rejects the first
service test before encryption. The shared adapter now records the field
as optional in the layout and initializes it to one for CPU descriptor
copies, which have no DMA alignment requirement. The 4A102 layout omits
that field and retains its inherited fixed 16-byte check. Bounds and overlap
controls pass. Both rebuilt target integrations pass all six cipher cases
and seven service cases, including the first submission that previously
failed and the deferred 8 KiB operations.

## Registration and normal platform startup

7E18 metaclass registration requires a real OSKext registry record for each
original adapter. Its integration uses `OSUnserializeXML` and
`OSKext::withInfoDictAndPath`, followed by the kernel's ordinary
`preModLoad`, meta-constructor and `postModLoad` sequence. The identities are
`org.applehv.A64MMC` and `org.applehv.SoftwareAES`. The table marks this
requirement explicitly; the old 4A102 contract needs no added registry entry.

The platform and power-root service must exist before publication. The
integration uses the stock matching/wait API with a bounded timeout and
checks both objects before starting storage. AES starts on a kernel worker
because its original base start waits for BSD readiness. It retains the
original secure-root callback and root-prefix classification; the root
device is `disk0s1`. Unsupported fused-key capability properties are omitted
because that hardware is absent. No key, callback success, trust decision
or security-policy result is fabricated.

An earlier diagnostic reached the root mount but entered exec before the
stock file-integrity service had initialized, producing a null-lock panic.
Waiting for that service exposed the missing dependency instead of changing
its checks. The current diagnostic removes the unsupported S5L8900X
compatibility match and its UART subtree while retaining the logical
`arm-io` container. The original file-integrity service then starts and
registers normally, and the unchanged BSD startup reaches userspace. The
earlier panic and readiness-timeout runs remain retained evidence.

The earlier intermittent BSD-name publication stall has a specific timing
dependency. `IOMediaBSDClient` requires the stock `IOBSD` resource: a check
after its property appears returns immediately, while an earlier check waits
for a matching notification. Captured IOSurface/IOResources waits and the
stock property/notification ordering support this diagnosis of the earlier
root-publication stalls. The captured waits came from runs that had already
mounted root; the precise notification order in a root-stalled run was not
captured. The final tree removes unsupported hardware matches and
allows stock resource publication and service startup to proceed; the
transport and its backpressure policy remain unchanged.

## Isolated read-only media and observed limits

The original 433,274,880-byte 7E18 HFSX root passes read-only `fsck_hfs` with
exit 0. Its source hash and copied-volume hash are identical. An original
GPT wrapper places it at LBA 2048 in a 512 MiB logical disk. That complete
logical disk, including its own backup GPT, occupies the beginning of a new
sparse 4 GiB QEMU eMMC backing file; the existing eMMC transport requires a
sector-addressed card larger than 2 GiB. The initial small-card rejection is
retained. No independent writable 3.1.3 data volume is attached at this stage.

Both the guest provider and QEMU backend are read-only for the 3.1.3 run.
The bindings request uncached MMIO through the kernel mapping APIs and check
the mapped end address. One stopped QEMU capture pairs the actual page tables
with `SCTLR=0x00c5383d`, short descriptors, `TRE=0` and `HCR=0`. It maps the
intended CCU and MMC2 physical pages with execute-never and zero TEX/C/B
fields. Under that observed regime these are Strongly-ordered, inherently
Shareable mappings, with neither inner nor outer caching. The clear
descriptor S bit does not change that classification. This follows
[ARM DDI0406C.d, section B3.8.2, Table B3-10](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e).
The capture establishes architectural configuration in QEMU, not physical
cache or interconnect behavior on the PinePhone.

The final 1.1.4 regression uses the rebuilt shared AES adapter and passes
six kernel NIST CBC cases and seven IOAES service cases. Original
userspace/client startup is observed at 21.06 seconds and clean reboot at
65.66 seconds; the complete run takes 69.2 seconds. Its read-only source
disk has the same logical-window hash before and after; guest data writes
stay in a 32 MiB RAM overlay. The earlier storage-only and AES regressions
remain recorded, including a prior unexplained early emulator exit. No
fresh `BOOT_TIME` observation is claimed for the final legacy run.

## Verification and remaining gate

The final shared-source snapshot passes 48 CTests and 492 Python
tests, plus focused storage/AES AddressSanitizer and UBSan checks. Synthetic storage
and AES layout cases exercise both profiles, preservation of inherited
methods, destination bounds and rejection without partial mutation. Review
found that C accepted zero inherited AES operation slots while Python
rejected them; the C check and both-profile controls now agree. The first
full run hit sandbox-only UNIX-socket, temporary Git signing and leak-checker
restrictions. A complete rerun passes with local sockets available,
process-local signing disabled for synthetic repositories and leak detection
disabled. The retained logs distinguish this environment retry from a
product failure. The compact record identifies the tested source hashes,
passing target and legacy runtime regressions, and passing repository audit.

Current 3.1.3 evidence includes a real read-only root mount and first
userspace entry: the trace records an SVC-to-user exception return to dyld,
followed by original user instructions and demand paging. It does not
establish a completed launchd startup, `BOOT_TIME`, headless SpringBoard or a
usable OS. The nine Data Abort observations in the final bounded trace
include demand paging and are not treated as a zero-fault result. The run
stops after dyld entry and the service tests without an Undefined Instruction
or fatal panic. The IOAES submission failure is resolved and checked on
both builds; the earlier failing run remains part of the evidence.

No new emulator model is added. No phone profile, partition, saved photo,
rollback file, recovery selector or PMIC setting is changed by these tests.
The diagnostic ARM1176 PPMR omission still requires a reviewed A53 handling
decision before physical execution. The next ordered gate is the first
3.1.3 SWP inventory and CPU/trap coverage, then headless
original-userspace startup in QEMU. Physical staging follows the requested
gates and the existing recovery and storage-integrity procedure.
