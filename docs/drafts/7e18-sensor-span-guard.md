# 7E18 sensor payload: bounded live mapping admission

2026-10-07. Original native implementation and offline fixtures only. No phone,
UART, staging, router, automount, PMIC, or Apple userland changes were performed
by this helper.

The `iphone313-emmc-sensor-stream2-normal1` candidate adds one opt-in parent
preflight before either payload CRC and the first sensor RUN. A failed preflight
records its actual error in the existing parent report, panics, and reaches no
sensor code or bus operation. Its existing early 16-second watchdog and finite
120-second pet lease retain RTC F recovery. The accepted input, camera, storage,
CPU policy, and earlier stream1 artifacts are preserved.

## Exact admission

The unchanged sensor flat is 16,944 bytes at VA `c0880000`, PA `50880000`.
Its five page-rounded pages end at VA `c0885000`, PA `50885000`. The guard checks
all five, including the last partial page containing mutable data/BSS.

On an already admitted CPU0 callback, it masks IRQ/FIQ, reads live TTBR1,
TTBCR, SCTLR and DACR, and accepts only little-endian ARM SVC entered with IRQs
enabled. It requires TTBCR exactly 2 (N=2, EAE/PD0/PD1 clear), SCTLR M and the
former XP/RES1 bit set, and AFE/TRE/WXN/UWXN/EE clear. Unknown regimes fail;
the guard does not try to repair them.

Each page receives an architectural privileged read translation. Each table
word's PA must be aligned and inside `50000000..57400000`; its existing linear
alias, PA plus `70000000`, receives a separate translation **before** the word
is dereferenced. A failed or foreign alias stops without reading it. The walk
supports the observed supersection and coarse/small-page formats only. A
supersection requires all sixteen consecutive descriptors to agree and all
extended PA fields to be zero. Standard sections and large pages are rejected.

The exact expected sensor PA, client domain, privileged RW AP 1–3, and cleared
XN/PXN must agree with the current descriptors. RW is intentional because this
flat includes mutable data/BSS; architecturally readable AP 5–7 is rejected for
this payload. Only the native observed TEX=0, C=B=1 Normal memory encoding is
admitted. Other encodings, including Device and Strongly-ordered, are rejected.
There are no descriptor, permission, cache-policy, TLB or clock writes.

The complete incoming PAR is saved with MRRC and restored with MCRR before
restoring IRQ/FIQ on every path that performed a translation. r9 stays fixed.
The bounded worst case is 90 translations and 85 table-word reads. The report
and five raw PAR/L1/L2 records print after leaving the critical section. On an
error, each `pa` field denotes the expected PA; the raw PAR records the result.

## Architectural evidence

Cortex-A53 implements ATS1CPR as `MCR p15,0,Rt,c7,c8,0`; PAR64 is accessible
through MRRC/MCRR. SCTLR's legacy XP bit is RES1 on this CPU. The operation
checks a current privileged data read, so the descriptor execute checks are
necessary separately. [Arm Cortex-A53 TRM, DDI0500J, Table 4-138 and SCTLR, pages 4-181–182](https://documentation-service.arm.com/static/6040c321ee937942ba301626)

The short-descriptor formats place coarse PXN at bit 2, section PXN/XN at bits
0/4, and small-page XN at bit 0. Supersections belong to domain 0 and require
sixteen repeated entries. TTBR1 remains a 16 KiB table with N=2. PAR's short
supersection result combines PA[31:24] and VA[23:12]; extended addresses and
long-format results are rejected. Any instruction fetch must use Normal
memory. [Arm ARM DDI0406C.d, A3.5.7, B3-1323–1325, B3-1354–1358, B4-1658–1660 and B4-1743](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e)

The original firmware and retained old running QEMU snapshot both use the
native `5004040e` supersection for this virtual interval. That historical
snapshot does not establish the current enlarged-RAM phone mapping. The new
guard observes it at the actual first call instead of assuming it from a slot
layout or unrelated USB run.

## Offline checks and frozen candidate

Eight focused methods passed: original host UBSan fixtures, actual compiled
QEMU A53 ATS/PAR instructions, wrong-span compile rejection, and the existing
parent admission and sensor wrapper checks. Negative fixtures cover missing
and foreign target pages, unsafe aliases before dereference, descriptor and
PAR formats, XN/PXN, AP/domain, memory attributes, inconsistent repeats, wrong
CPU/mode/regime, and IRQ/FIQ/PAR restoration after failures. The QEMU fixture
uses its own tables with HCR.VM=0, no firmware, disk, or NIC. It also verifies
r9 and the last page. PAR memory-attribute behavior is not claimed from QEMU.

Macro-off objects remain byte-identical with the correct 4A102 binding header:
minimal `25bcc3a3…18246d4e`, battery/touch `02a0cf2f…d2dc3a1`, and default 7E18
`797968a2…2e51a0ca`. The complete accepted 7E18 input rebuild remains 27,304
bytes, SHA-256 `c87a9c4d532d7238496e5be4ab4c87d16c446eaec96541543b7ad6e7ccc867d5`.

Frozen receipt: `work/sensor-parent-wrapper-20261007-001/span-guard1/receipt.json`,
SHA-256 `7093c5f81632084a04e90ec944012653478e2eff063143840800fcde75625642`.
The same receipt is copied to `profile-stream2-normal1-freeze.json`.
Profile: `work/emmc-boot-20261006-001/iphone313-emmc-sensor-stream2-normal1`.

| Artifact | Bytes | SHA-256 |
|---|---:|---|
| Manifest | — | `21e70e97be2c61b0895217e67ccda8529ef5de758843fa7be36a346a5e05069d` |
| Guarded input | 33,760 | `2ed7f0328d21c7faa411412d60f4f95ca3e0ec8e07b15ff3eb86d504d14d607e` |
| Unchanged sensor flat | 16,944 | `a9bbc1bc60ef50c30fcfff2012869fb088f146a2f41fb638c01a553d6bf8823d` |
| Hooked kernel RAM | 8,196,096 | `9e55a81ef65d68e52854848d57812d853ac616f4cc9805378174cac31cb71bdb` |

Input ends at `c08483e0`, leaving 31,776 bytes in its slot. Sensor ends at
`c0884230`. The full links contain no unresolved imports. All eighteen input
hook edits check the accepted reconstructed RAM preimages; all six runtime
primitive fingerprints and two retain slots match before and after those edits.
Every loader and boot argument remains checked against the native region plan.
No USB transport or PHY lease is linked into this sensor-only profile.

The first un-frozen stream2 build is retained as superseded build evidence.
It lacks the final Normal-memory restriction and **must not be staged**.
Only `sensor-stream2-normal1` is the frozen guarded candidate. Stream1's
manifest and freeze retain their original hashes.

## Remaining physical gate

No current phone translation or sensor execution is proven yet. The parent
owns the accepted single-CPU policy with EL2 HCR.VM=0 and retained code/table
lifetime. EL1 ATS does not rediscover that EL2 state, join callbacks, or audit
every mapping alias; the guard does not claim otherwise.

One bounded sensor-only COW trial may now observe `sensor span rc=0`, all five
page records, then the real finite mode-1 100-attempt start and raw samples.
Acceptance additionally needs original cleanup/CLEAN_STATUS success and
automatic RTC F recovery with protected-region readback. A nonzero span result
is a genuine blocker to record, not permission to alter mappings. Stock
rotation and orientation hand acceptance remain later work.
