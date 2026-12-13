# Bounded A53 SWP backend

The new `swp_backend`, `swp_platform_a53` and `swp_bridge` sources reuse the
existing SWP/SWPB decoder. They supply an original atomic exchange backend and
one exception-call bridge. The accepted private SWP builder is unchanged.
These sources have original host and QEMU tests; no firmware hook installation
or physical PinePhone execution is established by those tests.

The backend requires one Cortex-A53 CPU, the validated immutable EL2 receipt,
stage 2 disabled, the reviewed little-endian short-descriptor MMU regime and
enabled caches. It masks IRQ/FIQ, checks the live lifecycle sample, performs
`ATS1CUR` and `ATS1CUW` on the original user VA, and reads PAR after ISB. Both
translations must agree and describe Normal inner/outer Write-Back memory.
The complete access must also fit an explicit physical RAM interval with an
exact approved PAR attribute pattern, including NS/shareability. No defaults
approve a physical region or an unmeasured hardware attribute pattern.

The production word and byte loops place matching LDREX/STREX instructions
next to each other, use the original user VA, and stop after 16 failed stores.
No copyout pretouch, permission change, physical alias, VM call, allocation or
scheduler entry occurs in that critical section. The integrator must keep
code, stack, callback data and page tables resident and exclude mapping changes,
other CPUs and external writers during it. This is not a multiprocessor or
page-pinning API. An unexpected external abort during an exclusive access has
no generic recovery here; the narrow, reviewed Normal RAM contract is required.

| Result | Saved user state and continuation |
| --- | --- |
| Successful exchange | Write old value to Rd and advance PC by four; byte result is zero extended. |
| False ARM condition | Advance PC by four without entering the memory backend. |
| AT permission/translation fault | Preserve all registers/PC/CPSR; write DFSR/FAR only, then tail-call stock data-abort handling after restoring masks. |
| Sixteen failed exclusive stores | Preserve the entire frame and memory; return through the stock user-return path to retry the original PC. |
| Unsupported regime, PAR, RAM, encoding or alignment | Preserve the frame and use the stock undefined path. |

The short PAR fault adapter maps PAR[6:1] into DFSR[12,10,3:0] and sets WnR
from the failed logical read/write check. PAR has no Domain field: Domain is
synthetic zero, which the two reviewed stock fault-type dispatches do not use.
It does not claim a bit-exact reconstruction of every possible DFSR. Unaligned
word SWP and legacy aligned-down/rotate behavior are outside this backend.

The shared frame is 80 bytes: r0-r14 at 0..56, PC at 60, CPSR at 64, DFSR at
68, FAR at 72 and an untouched spare word at 76. The bridge preserves the
original SP and callee-saved registers, including r9, and aligns its C call to
eight bytes. Stock fallback retains the original r0/r1 and LR; data-abort
fallback passes r0=frame and r1=4. The callbacks may enter VM or not return, so
no global recursion flag or critical-section state survives that handoff.
Compile the C sources with `-marm -mfloat-abi=soft -ffixed-r9`.

Both exact kernel profiles live in
[`native-bindings.json`](../../../specs/guest/native-bindings.json).
[`swp_bindings.py`](../../../applehv/swp_bindings.py) validates the frame,
instruction states, build-specific thread source and four site guards, and
emits typed callback data. Whole-input hash selection and original site guard
checks precede any integration. Only the user undefined call is eligible for
replacement; frame-save, kernel-undefined and stock-abort sites are guards.
An already installed older hook fails the original-call guard and needs a
separately reviewed transition on an isolated work copy.

Run original tests with:

```sh
python3 -m unittest tests.test_swp_backend tests.test_swp_bindings -v
python3 scripts/run_swp_backend_probe.py --out work/swp-backend-fresh-output
```

The 2026-10-02 focused run passed 19 tests, including the existing decoder,
undefined classification and native-binding checks, with ASan/UBSan enabled
for the C backend/decoder fixtures. LeakSanitizer was disabled because the
runner uses ptrace; no allocator is used by this backend. The original CPU
probe passed normal, forced-retry and unexpected-UDF negative variants.

QEMU 11.1.1 has two material limitations here. Its A53 TCG model executes SWP
directly, and its successful short-format PAR omits cache/shareability fields.
The unmodified backend demonstrably rejects that raw PAR. Only the original
probe fixture uses a UDF trap followed by a saved-PC adjustment to a SWP word,
and supplements successful PAR attribute fields from its own fixed section
descriptors. Failed AT results are never changed. Reports and serial output
identify these synthetic inputs; they are not enabled by a production binding.

Actual emulated-CPU checks cover user read/write AT permissions and PA,
word/byte exclusive exchange, IRQ/FIQ restoration, both incoming bridge stack
alignments, saved registers, read-only/unmapped/kernel-only faults and the
16-attempt bound. The COW stub copies to separate backing and changes the
mapping only after the critical section. This validates the original adapter
ordering, not Apple's VM implementation. Real A53 SWP trap origin, hardware
PAR attributes, cache/coherency behavior and firmware execution remain separate
acceptance tests. QEMU success does not establish those facts.

Primary references:

- [Arm DDI 0406C.d](https://documentation-service.arm.com/static/5f8daeb7f86e16515cdb8c4e): B4.1.112 short PAR fields, B4.1.52 DFSR, B4.2.4 translation operations, A3.4.5 exclusive-access restrictions.
- [Cortex-A53 TRM DDI 0500E](https://documentation-service.arm.com/static/5e9075f9c8052b1608761519): 4.4.8-4.4.9 A32 translation operations, 4.5.60 PAR (implementation bit 8 is RES0), 6.5.1 and 7.6.1 exclusive external-abort limits.
- [QEMU v11.1.1 SWP translation](https://github.com/qemu/qemu/blob/v11.1.1/target/arm/tcg/translate.c): `trans_SWP`/`trans_SWPB` execute an atomic exchange without a v8-disable check.
- [QEMU v11.1.1 address translation](https://github.com/qemu/qemu/blob/v11.1.1/target/arm/tcg/cpregs-at.c): `do_ats_write` omits attribute bits from the short-format success result.
