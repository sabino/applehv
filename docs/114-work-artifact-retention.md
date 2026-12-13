# 114. Work artifact retention and disk recovery

Disk maintenance runs between hardware windows. Complete the phone's recovery
check, release the UART reader and restore udiskie/gvfs first. Disk maintenance
does not authorize a partition-table change, phone trial or protected-region
write. The owner approved the 5 October manifest with SHA-256
`1677c7f9d7e4100ea981a705353c189020874ead1425af646783a54bf18816dd`.
Its original operation list remains unchanged; failed admissions are omitted
and recorded as retained paths.

## Inventory and evidence

The read-only audit is under `work/disk-cleanup-20261005-001/`. Its inventory
records each regular file over 20 MiB, logical and allocated sizes, timestamps,
full-file SHA-256 or an unambiguous report digest, committed exact/ancestor
references, runtime dependencies and Btrfs extent allocation. Reports containing
only a partition or logical-window digest do not establish a whole-card digest.
The owner approved complete sparse-content fingerprints for temporary cards
in this legacy inventory. These are labelled separately from ordinary
whole-file SHA-256. The fingerprint covers file size, fixed 2 MiB logical
chunk offsets and nonzero chunk hashes; omitted chunks are entirely zero.
Original inputs, rollbacks and regression inputs retain ordinary SHA-256.
Identical complete FIEMAP mappings may share one freshly computed digest;
unusable or encoded extent mappings do not receive that shortcut.

The large-file scan finds 1,297 files and 589.46 GiB of summed allocation.
All 115 files named `data.img` are 31,268,536,320-byte sparse eMMC cards, not
512 MiB volumes; their combined allocation is 140.81 GiB. Whole-tree Btrfs
allocation is 650.34 GiB, with approximately 350.02 GiB exclusive and 28.36 GiB
of distinct shared extents. These figures describe this audit snapshot, not a
promise of recovered space. Btrfs file totals count shared copies repeatedly;
actual free-space change is measured after the operation. Snapshot absence was
reported by the owner; the unprivileged subvolume-list query was denied.

Preserve original firmware/container inputs and their provenance, all recovery
archives, the immutable first 7E18 1 GiB rollback, selector backups, the accepted
M68/N45 root/data baselines, current 7E18 camera/input/USB/sensor work and files
touched in the preceding 72 hours. Keep every build, staging and regression
input, including transitive inputs from private frozen scripts. Original
Apple inputs and derived images remain ignored; commit only original tooling,
documentation and compact hash/provenance records.

The frozen 1.1.4 regression needs at least:

- `work/camera-app-20261001-001/run_qemu3.py`, `profile4/`, `storage-cow1/`,
  `qemu1/report.json` and the full `qemu1/data.img`.
- `work/spinlock-launch-ab-20260930-001/qemu9-production-launch/command.json`
  and its retained loader/drive inputs.
- `work/m68ap-native-20260930-001/device-tree-qemu5.bin` and the original
  exact-build QEMU executable named in the frozen command.
- `work/spinlock-atomic-20260930-001/qemu9-data-clean.hfs`, used to reconstruct
  the production launch seed.

The accepted M68 camera data baseline is
`work/camera-app-20261001-001/post-phone16/data-post.hfs`, SHA-256
`79e39d8a0589b29d803cbc1a590c4f2198cc9f739e620b88a030f4d28df6d791`.
The retained N45 production data has SHA-256
`2e8660cc0e9d6117db7ae29454cbf7b05ddf04bd85283e0776a8a0efc8891f45`;
a full copy is retained in the current 7E18 physical-preflight directory.
Accepted profiles and archived boot bundles stay available alongside these
volumes. A compact hash record alone is never a replacement for a rollback.

The owner-feedback candidates additionally require the accepted camera
`module22/report.json`, `profile29/` and the source snapshots and provenance
under `work/owner-feedback-20261005-001/camera-accepted-source/`. The public
manual-input builder first reproduces module22 byte-for-byte before changing
its input policy. Preserve all pinned and additional header dependencies;
current shared source alone does not reproduce that historic 32 KiB module.
Keep `work/camera-capture-20261001-001/input1/` and
`work/native-touch-gate0-20260929-001/build-native-battery-phone21-fingers/`
for the exact legacy mapping/callback bindings, plus the existing
`work/camera-app-20261001-001/jpeg-probe-env/` used for explicit ARM execution
tests. The new RAM, selector, battery, manual Camera, final-halt and finite
sensor-trial candidates and receipts remain active dependencies. The sensor
receipt is under `work/sensors-7e18-20261006-001/trial-review-001/`.
Do not retire any failed boot evidence or its readbacks while its recovery or
diagnosis remains unresolved.

## Cleanup admission and execution

The proposed manifest has four classes:

| Class | Admission |
| --- | --- |
| KEEP | Protected inputs, active dependencies, recent files, representatives of accepted milestones and every unresolved ambiguity. |
| DEDUPE | Equal full-file size and digest; retain all paths using a verified Btrfs reflink and atomic replacement. |
| REMOVE | Finished, regenerable outputs with committed conclusions/hash evidence and no protected or active dependency. |
| COMPRESS | Unique evidence images that are unnecessary as direct runtime inputs; retain a lossless archive and verified original digest. |

Show class totals, estimated physical savings, the largest thirty removals and
uncertainties before applying legacy cleanup. The approval identifies the
exact manifest digest. Recheck file identity and hashes before changing files,
refuse changed files or links, and journal each action. Never use a recursive
directory deletion. Do not infer disposability from a missing citation alone.
Historical pre-write digests require current-content verification. The guarded
application rehashed 186 historical claims using standard whole-file SHA-256,
found six stale claims and conservatively retained eight paths, including two
dependent reflink targets. Read-only verification permits retained hard-linked
backups; mutation helpers continue to reject hard-linked inputs.

`scripts/reflink_work_images.py` previews the DEDUPE entries without changing
them. Applying requires `--apply`, `--approved-sha256` matching the manifest,
and a new `--receipt`. Its original helper verifies both entire files and the
clone, requires the same filesystem, preserves target permissions, ownership,
mtime and extended attributes, then atomically replaces the target. Unsupported
reflinks and failed checks leave the original intact. Hard-linked files and
symbolic links are refused. Replacement necessarily changes inode and ctime.

The legacy plan also identifies identical 2 MiB ranges inside otherwise
different retained images. `dedupe_identical_range` verifies the source range
freshly or through an exact unchanged-file receipt, uses Linux
`FIDEDUPERANGE` to compare every target byte in the kernel, and rehashes each
target range afterwards. It preserves each pathname, inode and file contents. Original
inputs and recovery archives serve only as sources for this range operation.
The manifest lists each source, target, offset, length and range digest.
After sharing, recheck each affected image's complete content. A matching
complete sparse fingerprint proves that its previously recorded ordinary
whole-file digest is unchanged; the fingerprint itself is never described as
an ordinary whole-file digest.

The proposed 5 October plan retains 807 large files, reflinks 153 identical
whole-file copies, removes 128 derived outputs and compresses 209 old unique
HFS readbacks. Sharing ranges in 331 retained images adds approximately
81.53 GiB to the physical extent-union estimate. The combined model estimates
271.07 GiB (291.06 GB) before archive overhead. Seven verified compression
samples project about 0.03 GiB of archive overhead, but this remains a sample
estimate. References outside the inventory can reduce the actual space freed.
The owner approved this exact manifest before execution.

The approved application omits those eight held paths: 148 whole-file
reflinks, 128 removals, 209 compressed readbacks and 104,852 identical range
operations in 328 retained images remain eligible. Whole-file and range
journals support bounded resumable execution. Compression requires a complete
decompression SHA-256 match before the raw path is retired; range sharing
finishes with a complete-content check for each affected image.
After completing range sharing, refresh the already-approved whole-file copies whose
canonical image was a range target. Their contents remain identical; all
copies must reference the final canonical extents to release older extents.
Use the completed journals and current content proof, not the original inode
snapshot, when admitting this final reflink refresh.

The whole-file phase completed: 148 reflinks, 128 removals and 209 compressed
readbacks, each archive verified by full decompression SHA-256 before removal
of its raw copy. The archives occupy 1,086,666,488 file bytes. Eight held paths
and all 310 uncertain files remain retained.

At the owner's request, range sharing stopped after the first 10,000-operation
batch. The resumable journal is `applied-ranges-001.jsonl`; 94,852 eligible
operations and the final canonical reflink refresh remain deferred. No second
batch mutated files. Verify complete contents only for the 60 images touched
by the completed batch. The new bounded bulk helper was tested on an original
Btrfs fixture; the completed legacy batch used the preceding single-range
helper.

The owner narrowed post-cleanup verification to `make test`, the required
repository audit, the frozen 1.1.4 QEMU boot/reboot regression, a 7E18 QEMU
smoke boot and a pinned-source byte-identical rebuild of accepted 7E18 boot
payloads. The earlier staging preparation dry run remains recorded; it is not
repeated. Record actual free space and `df`, then stop disk maintenance. QEMU
evidence does not stand in for another physical acceptance test.

Post-cleanup checks pass 62 CTests and 634 Python tests, with the repository
audit passing. All 60 range-touched images retain their complete contents.
The unchanged frozen 1.1.4 recipe passes its original gate and reaches
`MACH Reboot` at 241.93 seconds; its full backing-card SHA-256 is unchanged.
`BOOT_TIME` is absent in this run, so the extra wrapper banner check failed
and is retained separately. No completed startup banner is claimed. The
40-second 7E18 smoke reaches root and both AES checks, without `BOOT_TIME` or
a physical/UI claim. The pinned `969b530` rebuild reproduces all 13 accepted
boot payloads byte for byte; parent payloads are reused and preparation
manifest metadata differs. The compact
[execution record](../validation/work-artifact-retention-2026-10-05.json)
pins every result and the partial journal.

Final maintenance `df -h` reports 893G total, 643G used, 249G available and
73% usage. Actual net recovery is approximately 202 GB from the execution
journal's starting free space; it is lower than the complete-plan model because
range sharing and canonical refresh remain deferred. UART is released and
both udiskie and gvfs are running. Further cleanup requires a new owner request.

## Retention for new completed trials

Retain reports, ordinary UART/summary logs, hashes, scripts and build outputs.
Never rotate original inputs, first rollback images, recovery archives, clean
accepted baselines or current build/regression dependencies.

Keep one full readback per accepted milestone and the last three completed
trials per profile. An unresolved fault may retain additional readbacks until
its evidence is no longer needed. Record full-file hashes and source provenance
before committing a result. After that commit, remove verbose QEMU instruction
traces and unused regenerable cards, RAM dumps and panel raws. Prefer reflink
copies when producing image work copies; share byte-identical images
automatically with the verified helper while retaining all paths. Compress
older unique evidence only after checking dependency closure and validating
decompression against its original full-file hash.

Apply this bounded retention to new completed trials. Legacy files require a
separate reviewed plan. Stop maintenance before starting another hardware run.
