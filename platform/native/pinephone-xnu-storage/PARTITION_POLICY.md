# Root partition write restriction

The original `partition_policy.c` helper returns zero only for GPT partition
ID 1. Every other partition receives the provider's exact writable value. The
Thumb shim changes the writable argument to `IOMedia::init`; it preserves the
neighboring attributes and whole-media arguments. The provider's bounded write
guard and read-only RAM-COW backing remain separate requirements.

The two exact-kernel records in `specs/guest/native-bindings.json` describe the
callsite, displaced-instruction hash, saved partition-ID location and register
assignment. They contain ABI metadata and hashes, not firmware instructions.
`applehv.partition_policy.emit_partition_policy_header(profile)` validates a
profile selected by exact kernel SHA-256 and emits the assembler parameters.
The profile builder must also verify the displaced four-byte hash against the
stock input before changing its private work copy.

| Build | Saved partition ID | Incoming writable | Original register assignment |
| --- | --- | --- | --- |
| 4A102 | Original SP + `0x28` | `r0` | `r0 = r4`, with ADDS flag effects |
| 7E18 | Original SP + `0x34` | `r8` | `r2 = r8`, without flag changes |

Both callers pass writable at original SP + `0x14`. The older and newer media
initialization slots are `0x38c` and `0x398`, respectively; these cannot be
substituted for one another.

Compile `partition_policy.S` and `partition_policy.c` for Cortex-A53 Thumb with
soft floating point and fixed `r9`, including the emitted header. Enter
`ahv_partition_policy_entry` with a four-byte **B.W**, preserving the caller's
LR. Link the external absolute symbol `ahv_partition_policy_resume` to the
recorded resume address with its Thumb bit set. This is a separate shim; it
does not change the storage bootstrap structure or existing adapter entrypoints.

The shim saves scratch registers, LR and APSR before its policy call. It retains
the original SP separately and aligns a temporary C-call frame to eight bytes,
including when the Darwin caller's SP is four modulo eight. It restores the
original stack and flags, then performs the recorded register assignment. Thus
4A102 gets the original ADDS flag effects and 7E18 retains the incoming flags.

With `AHV_PARTITION_POLICY_DIAGNOSTICS=1`, the helper exposes the 48-byte
`ahv_partition_policy_stats`. Root, data and other records begin at offsets
0, 16 and 32. Each contains four 32-bit words: saturating call count, original
writable value, resulting writable value and last partition ID. Updates use
atomic 32-bit operations and no logging. A snapshot during a call can mix
record fields, so relate values to counts after partition discovery settles.
Diagnostics are disabled by default.

The focused host tests check exact-build selection, malformed metadata, the
restriction rule and bounded diagnostics. Run the original no-disk CPU probe
with a fresh output directory:

```sh
python3 scripts/run_partition_policy_probe.py --out work/partition-policy-probe-001
```

Each positive build exercises 640 cases through the production shim using B.W:
both stack alignments, root/data/other IDs, writable and read-only inputs,
caller/callee registers, LR, APSR NZCVQ/GE, the original stack frame and canaries.
Normal fixtures override only the resume relocation. A deliberately incorrect
writable-slot binding is a negative control and must fail the frame check.
The probe runs only original code in Cortex-A53 QEMU TCG. It does not attach a
disk, execute Apple software, or establish physical-device execution.
