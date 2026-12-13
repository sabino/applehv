# 115. 7E18 native driver RAM reservations

The owner requests driver headroom before USB enumeration work. The accepted
camera occupies 31,884 of 32,768 bytes (97.3%); input occupies 27,264 of 28,672
bytes (95.1% with the permanent final-reset preparation). This change gives
each a separate 64 KiB slot and reserves 128 KiB for USB. Camera speed work
remains paused.

The [region table](../specs/guest/native-driver-regions.json) is selected only
for the exact 7E18 Mach-O hash. `4A102` keeps its original timer-tail layout.
The existing physical kernel arena remains `0x50000000..0x57400000` and its
virtual base remains `0xc0000000`. These addresses describe RAM, not disk
regions or partition-table entries.

| Adapter | Physical reservation | Virtual reservation | Current payload |
| --- | --- | --- | --- |
| Input, touch, battery, halt | `0x50840000..0x50850000` | `0xc0840000..0xc0850000` | 27,304 bytes, 41.7% with the battery attachment fix |
| Shared camera/H1ISP | `0x50850000..0x50860000` | `0xc0850000..0xc0860000` | 31,884 bytes, 48.7% |
| USB | `0x50860000..0x50880000` | `0xc0860000..0xc0880000` | Reserved; not loaded |
| Sensors | `0x50880000..0x50890000` | `0xc0880000..0xc0890000` | Reserved; not loaded |
| Spare | `0x50890000..0x50900000` | `0xc0890000..0xc0900000` | 448 KiB reserved |

The only boot-argument change is the first-free physical page at offset 16:
`0x50840000` becomes `0x50900000`. The additional reservation is 768 KiB.
Every slot, including unloaded USB/sensor/spare slots, lies below that
frontier. The complete layout check also reserves the exact 7E18 initial
translation-table writes (36 KiB) and eight early allocation pages. Old
loads, new driver slots, tables, scanout, initializer and handoff ranges must
be aligned, backed and disjoint.

The input builder's explicit `--native-region-plan` option links input at the
new address and leaves its original 64 KiB timer image unchanged. It checks
the old timer tail remains empty. It does not enlarge that timer across the
adjacent storage/JPEG, AES or CPU-policy images. The camera builder already
accepts bounded placement; rebuilding it at the new address uses the accepted
sensor plan, original sources and exactly the accepted kernel JPEG payload.
The storage/JPEG image is byte-identical. The accepted activation/display
module prefix and AES prefix are retained; obsolete owned adapter tails are
cleared in the isolated profile.

Private build evidence is under `work/native-driver-regions-20261005-001`.
`input-legacy1` reproduces all three original normal-profile binary hashes;
`input1` and `camera2` hold the relocated builds. `camera1` selected an older
diagnostic JPEG parent and failed the accepted-parent comparison; it is
explicitly rejected and was never staged. `profile1` combines the reservations
with the tested direct EL2 reset and permanent final-drain-only fallback.
Its U-Boot script checks each payload length and CRC, propagates every failed
step, and gates `booti`. It is an isolated `/profiles/iphone313-regions1` entry.
The original accepted profile remains available.

Software acceptance checks exact identity, minimum headroom, overlap,
misalignment, stale bootargs/frontier, unknown builds, allocator collisions,
device-tree identity and the unchanged legacy placement. Physical acceptance
is still required: stage through AHVBOOT, source the checked profile, capture
the shifted table frontier and native input readiness, exercise Camera, then
clean restart to the selector and verify protected media and saved photos.
UART remains active throughout any owner test.

## Entry-table guard and rejected physical trial

The first isolated physical reservation trial stalled before XNU's first UART
line. Its selector, file loads and guarded `booti` completed. The capture
closed with the remote UART-release acknowledgment and SSH exit 0; udiskie
and gvfs resumed. No accepted profile was replaced. Protected-region readback
after this trial is pending the owner's physical reset to Jumpdrive.

QEMU reproduced the stall at physical PC `0x50834634` in our CPU adapter's
cold-entry failure loop. Bootargs correctly requested `0x50900000`, but the
adapter still compared the entry translation-table address against
`0x50840000`. Moving the allocator frontier alone was insufficient.
`relocate_cpu_table_guard()` now checks the complete 64 KiB policy image and
the exact 16-byte prefix at offset `0x4658`, then changes that one owned
literal to the new frontier. Sixteen other equal-valued literals stay intact.
No Apple userland code or signed text changes.

The normal corrected candidate is
`work/owner-feedback-20261005-001/profile-trial5/`, manifest SHA-256
`13fce8bce9320f332022bbaa8d05fcad438011622a632b3a62a9265ee239c682`.
Its checked script loads the complete reserved layout, matching input hooks,
unchanged accepted camera and kernel JPEG, and the permanent final-only reset
fallback. Automatic reboot and the runtime watchdog remain disabled.
Its 100-second QEMU smoke reaches BSD root and AES service execution, publishes
the attached battery service and reports no panic. It uses the accepted QEMU
initializer and COW transport with the candidate's JPEG tail; it does not
exercise the physical initializer, real restart, Camera UI or `BOOT_TIME`.
An earlier corrected diagnostic boot failed the physical-storage fixture and
is retained as a failed experiment, not acceptance.

Nine focused reservation tests reject stale complete policy images, changed
prefixes and invalid metadata, and verify that only the intended literal
changes. [The follow-up record](../validation/pinephone-owner-feedback-2026-10-06.json)
pins both the rejected physical capture and the corrected software candidate.
On 6 October the corrected, isolated trial boots on the phone. The owner
accepts unlock, touch, battery/charging, Camera preview/shutter and opening the
new photo in Photos, then reports Power-slider shutdown and return to Jumpdrive.
UART remains open throughout the hand test and confirms the relocated input
and camera paths; it ends without a final halt marker. A later bounded probe
confirms the Jumpdrive shell. Keep the owner's shutdown result distinct from
that missing trace marker. The photo in this trial is volatile and is not a
persistence test.

Fresh read-only recovery verifies all 14 intervals: every protected region,
including both complete OS windows, data and GPTs, matches the pre-trial
baseline. Root/data checks pass and automount resumes. The
[hand acceptance receipt](../validation/pinephone-ram-hand-acceptance-2026-10-06.json)
pins the capture, owner statement and recovery. Primary production files remain
unchanged. An ordinary restart to the selector in the relocated profile and
production promotion still remain; USB enumeration follows those gates.
