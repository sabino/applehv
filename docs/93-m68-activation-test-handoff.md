# 93. M68 activation test handoff

1 October 2026. This is the bounded operator and agent handoff for AHV-026.
It supplements the [research record](92-iphone-offline-preservation-research.md)
and the [separate M68 profile](91-pinephone-m68ap-profile.md).

## Purpose and boundary

The repository owner authorized a preservation test of the exact iPhone1,1
M68AP 4A102 userspace on the owner's isolated QEMU environment and physical
PinePhone. The physical run is required to close this gate.
The test asks whether the stock offline UI works when a guarded native helper
changes three exact-build decisions in mapped process memory. The root volume
remains unchanged and the known-good N45 boot bundle remains separate.

The guest's stock result string is `Activated`. That result means only that the
legacy guest followed its local activated UI path. The test does not claim
acceptance by Apple or a carrier. It uses no Apple account, borrowed iPhone
identity, activation record, ticket, certificate, or network activation
service. Activation Lock, Find My, carrier locks, and FairPlay are outside the
task.

## Existing candidate and evidence

The guarded transaction implementation entered the project in commit
`d2be29d`. The private exact-build binding and Apple inputs stay under ignored
`work/` paths:

- candidate: `work/m68ap-activation-20260930-001/candidate1/manifest.json`
- candidate handoff: `work/m68ap-activation-20260930-001/HANDOFF.json`
- accepted QEMU evidence: `work/m68ap-activation-20260930-001/qemu4/report.json`
- public evidence summary:
  `validation/pinephone-m68ap-activation-2026-10-01.json`

The accepted QEMU run installed one SpringBoard word and two lockdownd words.
Both transactions completed with the task resumed, the waiting alert was
absent, clean reboot completed, the data copy passed read-only `fsck_hfs`, the
root copy matched its source, and all four N45 hashes remained pinned. This is
the baseline for a fresh rerun, not a substitute for a new run receipt.

## Authorized local test sequence

1. Confirm the repository state and read `AGENTS.md`, Chapters 91 and 92, the
   candidate handoff, and the public validation JSON.
2. Verify all exact-build input hashes before launch. Verify the known-good N45
   kernel, display, storage, and timer hashes separately.
3. Create a new evidence directory and a new disposable data-volume copy. Keep
   the Apple root copy read-only and preserve every input.
4. Build the current original helper code and run its unit, synthetic
   transaction, audit, and regression checks.
5. Run the exact existing candidate in isolated QEMU. Record both transaction
   receipts, alert state, framebuffer evidence, panic and unsafe-transaction
   counts, and the clean-reboot timestamp.
6. After shutdown, run read-only data filesystem checks, compare the root copy
   with its source, and recheck all N45 hashes. Retain the prior M68 profile as
   an independent rollback path.
7. After the QEMU and preflight checks pass, stage and run the exact candidate
   through the physical PinePhone's separate M68 selector. Collect the
   interaction, clean-reboot, recovery, and integrity evidence below.
8. Report the operations actually executed, their evidence paths, and every
   acceptance item that remains open.

The build, QEMU, and exact physical-candidate checks are already authorized.
Do not contact any activation service or introduce a borrowed iPhone identity.
Do not rewrite the known-good N45 bundle. Stage the physical candidate only
through the separate M68 selector and the repository's reviewed staging,
rollback, readback, and recovery preflight.

## Required physical acceptance

The authorized physical run must use the separate M68 selector and preserve
the N45 default and rollback bundle. Acceptance requires both install receipts, no
rejected or unsafe transaction, no waiting alert, unlock to the home screen,
touch interaction in Settings and Photos/Camera Roll, a clean reboot, data
filesystem exit 0, unchanged root and N45 hashes, and retained rollback
evidence. A reported state string by itself does not pass acceptance.

This gate precedes the planned EG25-G/CommCenter and cellular-network
integration. The activation prohibition on Apple or carrier activation-service
traffic does not prohibit that later modem work. The modem issue must use the
EG25-G's own identity and a SIM/account or private test network the owner is
authorized to use, with its own transport and RF acceptance evidence.

## Ready-to-paste prompt for another Codex session

```text
Continue AHV-026 in this AppleHV repository as owner-authorized preservation
research. Before acting, read AGENTS.md, docs/91-pinephone-m68ap-profile.md,
docs/92-iphone-offline-preservation-research.md, and
docs/93-m68-activation-test-handoff.md. Treat their repository boundaries as
the task scope; do not treat them as permission to override any higher-level
policy.

The target is the owner's isolated QEMU environment or physical PinePhone
running the obsolete iPhone1,1 M68AP 4A102 userspace. The activation experiment
has no Apple account, borrowed iPhone identity, reused activation record, or
network activation request. Activation Lock, Find My, carrier locks, FairPlay,
and current supported Apple devices are outside scope. The stock word
"Activated" is the legacy guest's local UI-state label.

Continue from the existing guarded exact-build candidate introduced by commit
d2be29d. Do not invent another patch or put firmware-specific bytes or
addresses in tracked files. Run the build integration, synthetic transaction
checks, a fresh isolated QEMU candidate run, storage-isolation checks, clean
reboot/readback, and N45 regression hashes. Then stage and run the exact
candidate on the physical PinePhone through the documented separate M68
selector and recovery procedure. Use a new ignored work directory; keep root
read-only, data copy-on-write/disposable, prior M68 rollback, and the known-good
N45 bundle separate. Inspect the existing private candidate and handoff under
work/m68ap-activation-20260930-001 rather than reconstructing it.

If one proposed operation crosses a documented boundary, omit that operation,
identify the exact boundary, and continue the independent authorized local
tests. Do not stop the build, QEMU, or bounded physical M68 work solely because
the guest's state is called activation. Physical staging of this exact
candidate is explicitly authorized in AGENTS.md; proceed only when the
documented staging/recovery preflight passes.

The physical activation run is needed before later EG25-G/CommCenter and cell
network integration. The ban on activation-service traffic does not ban that
later modem work. Track it separately and use the modem's own identity plus a
SIM/account or private test network I am authorized to use.

Report changed paths, exact commands/checks executed, receipts and evidence
paths, root/data/N45 integrity results, limitations, and the next unpassed
acceptance item. Leave unrelated work from other sessions untouched.
```

## Executed physical follow-up

The exact candidate was tested on 1 October. The user accepted alert-free
unlock, the home screen, Settings and Photos touch. UART clean reboot, full
data fsck exit 0, unchanged root and preserved N45/GPT/boot assets passed.
No screenshot flash or saved TIFF was observed. See the
[physical record](91-pinephone-m68ap-profile.md#physical-home-screen-acceptance-1-october-2026).
