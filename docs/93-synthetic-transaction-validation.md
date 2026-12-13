# 93. Original transaction contract validation

1 October 2026. AHV-026. This checkpoint registers the original generic
transaction helper and the strict Boolean input guard in the existing iPod
setup-state transformer. The owner's separate candidate is documented in
[Chapter 92](92-iphone-offline-preservation-research.md); its physical UI
acceptance remains open.

The helper accepts at most twelve sorted, aligned words and callback operations
on one retained task/map. Synthetic host tests cover installation, repeated
installation, mixed-state rejection, permission validation before `ALREADY`,
permission restoration readback, each one-shot forward callback failure,
persistent partial writes and a protection callback that falsely reports
restoration. An unverifiable transaction returns `UNSAFE` and keeps its
fixture suspended. This is selected fault coverage, not exhaustive proof of
every combination of rollback failures.

The public helper contains no firmware-specific addresses or replacement
instructions. Its real VM callbacks remain an integration responsibility:
task suspension, private COW, effective cache synchronization and retained-map
lifetime cannot be proved with array-backed fixtures. The
[transaction specification](../specs/guest/transaction-contract.json) records
these limits. The separate ARM32 builder validates a freestanding soft-float
object; cross-building alone is not CPU execution.

## Reproducible original CPU probe

```sh
python3 scripts/build_transaction_linux_probe.py --out work/transaction-probe-next
```

This produces two static AArch64 Linux executables using the same original
host fixture and helper. A minimal original runtime implements only stdout,
process exit, assertions and memory copies. The positive executable must print
`ACTIVATION_PATCH_CONTRACT_PASS` and exit 0. The negative executable must print
`TRANSACTION_PROBE_ASSERT_FAIL: intentional negative control`, exit 1 and never
print the pass marker. Output directories cannot be reused and source/binary
hashes are recorded.

The physical test ran after source checkpoint `2752057`, on the PinePhone's
Jumpdrive Linux 5.7.0+ recovery system. Both executables were copied into its
RAM-backed root filesystem, hash-checked and run under a five-second timeout.
The positive fixture printed its pass marker and exited 0; the deliberate
negative control printed its assertion marker and exited 1 without a pass.
The temporary files were removed and the eMMC gadget stayed read-only.

All seven full before/after hashes match: N45 root and data, AHVBOOT, the SD
recovery boot partition, both physical GPT copies and the complete 1 GiB M68
logical window. There was no guest reboot, boot-selector edit, native-module
replacement or persistent disk write. This executes the original generic
transaction on the physical CPU in **AArch64 Linux userspace**. It does not
execute the ARM32 XNU integration or establish activated UI acceptance.

The first staging attempt stopped before execution because Jumpdrive has no
`/tmp`. The second ran both probes successfully; its report parser missed a
first SHA line prefixed by the telnet prompt. Independent reconciliation of
the retained complete logs verifies all seven hashes, and both failure reports
remain preserved. Host checks pass 36 CTests and 460 Python tests; the repository
audit and whitespace checks pass. See
[the compact evidence](../validation/pinephone-transaction-contract-2026-10-01.json).

The setup transformer now rejects numeric zero and one where a plist Boolean
is required. Pure transformation tests cover this guard; this checkpoint does
not run the positive HFS seeding path or alter a private data-volume image.
