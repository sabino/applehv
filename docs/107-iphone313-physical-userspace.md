# 107. iPhone OS 3.1.3: physical userspace and storage isolation

**Stage 3 passed on 3 October 2026 for the physical port and storage-isolation
gate.** Original 7E18 userspace reaches the launchd startup banner on the
PinePhone, completes full root/data filesystem checks and mounts a read-only
root with RAM-backed writable data. Jumpdrive recovery is subsequently
confirmed, and all 14 protected regions match their expected hashes.
Physical SpringBoard, a display, unlock and a usable phone remain unproved.
The [validation record](../validation/pinephone-iphone313-physical-2026-10-03.json)
pins the capture, candidate, staging, recovery and verification receipts.

This continues [the headless QEMU gate](106-iphone313-headless-userspace.md)
under AHV-033. The successful physical capture is `normal-session3/boot1.raw`
in the private experiment directory. Its fixed 180-second duration includes
U-Boot preparation; it is not a measurement of 180 seconds of guest execution.
The capture and SSH process both exit 0, and the UART reader is released.
There are no per-line timestamps, so the following numbers describe order,
not elapsed boot time.

| Physical observation | Capture line |
| --- | ---: |
| A64 RTC calendar initialized | 52 |
| Software AES: six NIST CBC cases pass | 88 |
| `BSD root: disk0s1` | 98 |
| Software AES: seven service cases pass | 127 |
| Original `launchd[1] has started up` banner | 128 |
| Full read-only root check reports volume OK | 145 |
| Full data check reports volume OK | 156 |
| `/dev/disk0s1` mounted at `/`, read-only | 158 |
| `/dev/disk0s2` mounted at `/private/var` | 159 |

The initial root preen reports `NO WRITE ACCESS`, an inconsistency and signal
8 before the successful full read-only check. Those messages are retained.
The subsequent launchctl diagnostics about a sysctl, a missing value and
`/etc/mach_init.d` also remain unresolved. The capture contains no panic,
`BOOT_TIME`, SpringBoard message or reset sequence. Successful filesystem
checks and mounts establish more than the earlier BSD-root announcement;
they do not establish completion of every userspace service.

The final candidate uses the normal AHVBOOT path and the
[existing native-bundle stager](../scripts/stage_pinephone_native_bundle.py),
with its Jumpdrive root/data hash preflight and host-mount refusal. Its
allowlisted `profiles/iphone313` directory keeps this bundle separate from
the accepted profiles. All 13 live files match the packaged manifest. The
last staging operation changes only `policy.bin` and `manifest.json`, with
their verified preimages in `rollback-normal-swp-relink-20261003-001`.
The selector is unchanged. U-Boot loads the 3,292-byte guarded script from
AHVBOOT and executes it with the normal `source` handoff; this boot uses no
ad hoc RAM substitutions.

The 3.1.3 logical disk occupies its own 1 GiB window starting at eMMC LBA
6,291,456. It contains its own GPT, unchanged 433,274,880-byte HFSX root and
512 MiB data volume seeded from 3.1.3's own `/var`. The shared provider
disables physical writes and admits data writes only to the existing 32 MiB
RAM overlay. Recovery discards that overlay. Startup fsck is observed; no
post-run check of the discarded in-memory filesystem is claimed.

After actual guest entry, the complete protected-region readback covers
N45 and M68 roots/data, both physical and M68 GPT copies, eMMC/SD boot
prefixes, the SD boot partition, AHVBOOT, the full M68 window and the full
3.1.3 window. All 14 comparisons pass. AHVBOOT is compared with its new,
intentional post-staging baseline; the other 13 expected hashes are
preserved. Host automount remains paused throughout the session. Recovery
checks find both USB LUNs empty/read-only, no phone MMC mounts and no host
exports or stale mounts. This applies the
[existing capture and recovery procedure](83-pinephone-uart-clean-reboot.md).

The port retains the lessons from the accepted 1.1.4 path:

| Requirement | Applied behavior |
| --- | --- |
| Explicit `serial=1` and early console routing | Keep boot progress visible before userspace and display publication. |
| Reviewed eMMC Device mappings and 64 KiB transfers | Preserve the shared transport's mapping bounds, queue backpressure, ordering and completion rules; no new hardware model is introduced. |
| Read-only root and RAM-only data | Preserve full fsck output and distinguish startup checks from post-run persistent-media integrity. |
| Defined ANX7688 reset/enable state | Use the existing ANX-OFF handoff; this capture records `receipt=1 ANX-OFF=1`. No PMIC-register change is added. |
| Consistent device-tree dependencies | Remove dangling references when omitting unsupported providers, retain the logical platform containers and allow stock service initialization. |
| Actual Cortex-A53 lifecycle policy | Use the shared cold-entry/cache/MMU contract and reviewed ARM1176 PPMR replacement; do not treat an omitted instruction as a hardware port. |

The [A53 lifecycle contract](../platform/native/pinephone-xnu-a53-lifecycle/README.md)
explicitly models the absence of ARM1176's peripheral port. It also accepts
the physical `HCR_EL2.SWIO` RES1 readback while continuing to reject every
other HCR bit. The raw receipt is preserved. This explains the hardware/model
difference without weakening the rest of the cold-entry or runtime policy.

One previous physical candidate reached the launchd task and then panicked:
relinking the CPU helpers for the SWIO correction had moved two functions,
while the SWP module retained their old direct `BL` destinations. Rebuilding
the linkage from the same original objects against the actual loaded CPU
ELF corrects exactly those two call instructions. The rest of the policy
and the other payloads remain identical. This is a per-build binding repair
to shared code. The failing capture is retained; firmware-derived binaries
and integration details remain private.

The earlier unserviced 16-second watchdog window ended too soon. The new
shared IRQ helper pets the already configured watchdog until an immutable
164-second deadline measured from timer initialization with the raw 24 MHz
counter, then stops. With the configured 16-second expiry, the nominal
latest reset is 180 seconds after that initialization; Jumpdrive startup
takes additional time. IRQ progress alone does not prove userspace progress.
The successful fixed capture ends before any reset sequence. A later UART
shell check observes Jumpdrive Linux and the expected eMMC identity, without
a requested manual power cycle. Watchdog expiry is the inferred recovery
mechanism: no reset-cause register or exact expiry time was captured. No
clean guest shutdown or executed PSCI reset is claimed.

The frozen shared sources pass 48 CTests and 525 Python tests, including
13 stager tests and the watchdog deadline test; the repository audit passes.
The default 1.1.4 IRQ payload remains byte-identical to the accepted timer
slot. A fresh existing-profile 1.1.4 regression passes AES, root mount,
`BOOT_TIME`, the framebuffer client and `MACH Reboot` in 72.58 seconds with
no panic and an unchanged read-only logical-disk hash. Its reboot marker
does not prove a completed platform reset. The corrected 3.1.3 candidate's
20.388-second QEMU check reaches root, both AES checks and dyld, preserving
the disk hash; it is not another complete Stage 2 run or a hardware SWP-trap
test.

Stage 2's separate QEMU crash reports establish SpringBoard main/UIKit and
the assertion `No window server display found`; that finding did not come
from a SpringBoard UART marker. The physical capture provides no equivalent
SpringBoard evidence, so its process state is unknown. Stage 4 must now
establish the original display consumer and physical output, then unlock
and interaction, while preserving the same recovery and storage boundaries.
No physical home screen is accepted by this milestone.
