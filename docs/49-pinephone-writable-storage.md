# 49. Native writable storage and userspace startup

Active issue: AHV-020. The native PinePhone QEMU diagnostic now mounts a second HFS volume at `/private/var`. Its original userspace reaches launchd service startup and a `BOOT_TIME` message. This remains a partial emulated platform, without a validated physical display, touchscreen, network or modem.

## Reuse of the original storage stack

The original XNU HFS implementation, VFS, partition matcher and IOBlockStorageDriver remain responsible for filesystem behavior. Our provider connects their memory-descriptor requests to the modeled A64 MMC0 controller. This change adds real CMD24 writes to the existing CMD17 reads; it does not implement HFS again or translate application filesystem calls.

The [card builder](../scripts/build_pinephone_hfs_card.py) accepts an optional second raw HFS+/HFSX volume. It aligns both GPT entries, updates primary and backup checksums, streams both source volumes unchanged into a new card, and verifies their hashes. Single-volume GUID/layout behavior is retained. Supported power-of-two capacities remain 64 MiB through 1 GiB. Explicit undersized or unsupported capacities are rejected.

The private test combines the original 4A102 root volume with an existing locally formatted 64 MiB HFSX data fixture. That data fixture contains 16 directories and no seeded regular files, activation records or device secrets. The 512 MiB card puts root at LBA 2048–575463 and data at LBA 575488–706559. Original fstab already requests the second device at `/private/var`; no fstab substitution is needed.

## Write and queue contract

[The transfer adapter](../platform/native/pinephone-xnu-storage/transfer.c) validates direction, descriptor length, sector alignment, media bounds and an explicit writable interval before transferring data. Writes copy each sector from the real descriptor, issue CMD24, and require controller completion. Partial failures return errors; earlier sectors are not rolled back. The initial native provider advertises one sector per request. Write capability is opt-in, and the default policy remains read-only. The new module requires the appended queue-lock callbacks; old binding structures are not binary compatible.

The first snapshot run permitted only data-partition writes. It mounted `/private/var` and launched services, but the original startup also attempted root-volume metadata writes. These were correctly rejected by that deliberately narrow interval. Other overlapping requests could hit the old one-pending-request admission limit. These are separate faults; their logs must not be labeled CPU incompatibilities.

The final provider uses a 128-entry FIFO protected by injected kernel IOLock primitives. One threadcall worker drains it, performs PIO, and invokes the measured legacy completion bridge. Transport operations and callbacks run outside the queue mutex. A callback can submit more work without recursively performing another transfer. Accepted requests receive one completion, including failures; a full queue explicitly fails admission.

The revised private writable interval covers both filesystem partitions in a disposable working card while preserving the original source volumes. GPT and the unused tail remain outside that interval. Synchronize-cache success refers to the modeled synchronous controller with no dirty provider cache; it does not certify a physical card or host power-loss durability.

## Executed controls and verification

The first relocation attempt overlapped the device-tree loader region, and QEMU rejected the layout before CPU execution. The corrected stage loads the original native MMC module separately into a reserved non-overlapping area. Firmware bindings and staged binaries stay under ignored private work storage.

The data-only-write snapshot control reports 139 writes and 137 protected-range transfer rejections. A further group of start failures without transfer-result records are consistent with the old admission limit, but were not individually proven to be busy rejections. The corrected 90.12-second snapshot run reports 2,230 sector-write records, no transfer failure, no queue-full event and no IOBlockStorage request-start failure. It reaches the root/data mount listings and launchd's `BOOT_TIME` message. The unchanged backing-card hash confirms snapshot isolation, not persistence.

The [write evidence checker](../scripts/check_pinephone_xnu_write_evidence.py) separately correlates descriptor copies, controller status, ordered completions and final per-sector checksums against before/after regular files. It streams the full card delta, rejects changes outside the permitted interval or without logged writes, and checks source stability. Its result alone does not prove a filesystem mount, a fresh guest read or power-loss durability. Synthetic controls exercise malformed, missing and contradictory records, corrupt output and out-of-range changes.

A separate 90.08-second file-backed run recorded 2,205 completed sector writes. Comparing the entire card found 54 changed sectors: 36 in the root partition and 18 in data, with none elsewhere. All changed sectors have completed write records, and final sector checksums match. Root metadata changed despite the root mount listing read-only. The strict checker nevertheless **fails** because the timeout cut the final read-descriptor log mid-line; the full UART and failed result are retained. This is evidence of guest writes reaching the working image, not a passed persistence acceptance test. That first capture alone does not validate a fresh boot.

A second, fresh QEMU process reused the working card and stopped through QMP at a complete log boundary. The strict checker passes: 697 completed sector writes, 15 changed sectors, no errors. It again mounts both volumes and reaches launchd `BOOT_TIME`. Before any new write to those LBAs, completed guest reads cover 53 of the previous boot's 54 changed sectors (36 root, 17 data); all logged checksums match the saved image and differ from the pristine input. LBA 599056 was not read. This establishes file-backed persistence and logged sector readback across processes. Filesystem integrity, application settings and physical durability remain untested.

See [compact evidence](../validation/pinephone-writable-storage.json) for these runs and source hashes. No physical storage was written.

## Reproduction and next boundary

```sh
python3 scripts/build_pinephone_hfs_card.py \
  --volume /path/to/private/root.hfs \
  --data-volume /path/to/local/data.hfs \
  --card-bytes 536870912 --out work/two-volume-card-next
python3 scripts/build_pinephone_xnu_mmc.py --out work/mmc-build-next
make test
python3 scripts/audit_repo.py
```

The build command produces original relocatable driver code, not a standalone bootable phone image. A complete userspace session, persistence of actual application settings, all app tests and real-device durability remain further acceptance gates. The source-port investigation also compares nearby ARM XNU trees to reduce dependence on version-specific private bindings.
