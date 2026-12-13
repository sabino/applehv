# 09. Firmware inventory, storage and provenance

## Read-only input model

All Apple artifacts are supplied outside the repository. The implemented tooling inventories a local ZIP-shaped IPSW or already prepared local files. It does not fetch Apple software, extract ZIP members, decrypt encrypted containers, obtain ROM contents, validate Apple signatures, activate devices or generate a bootable filesystem.

The inventory distinguishes the container from its contents. ZIP encryption flags are not the same as encryption inside a firmware payload. Successfully listing an IPSW therefore says nothing about whether an enclosed kernel or filesystem is readable.

## Implemented parsing limits

The ZIP inspector rejects traversal-style and absolute member paths, backslashes, drive-like paths, control characters, duplicate or case-colliding names, symlink entries and ZIP-level encrypted entries. It limits member count to 10,000, a declared member to 2 GiB, aggregate declared contents to 8 GiB, metadata plists to 2 MiB and unusually high expansion ratios for large entries.

Only bounded identity metadata from `Restore.plist` and `BuildManifest.plist` is read. Expected string fields and product-type lists are type checked. Other members are inventoried, not decompressed. A SHA-256 hash identifies the original archive. These limits are chosen for this legacy research tool, not for every modern IPSW.

The Mach-O inspector accepts a raw, little-endian 32-bit Mach-O. It checks the header, bounded load-command area, command sizes, segment file ranges, section counts and encryption-info ranges. It reports encryption metadata without decrypting anything. It is not a loader, disassembler, code-signature verifier or complete Mach-O semantic validator.

## Asset manifest

`manifest-create` records `bootrom`, `iboot`, `nor` and a `nand` directory for the N45AP recipe. File records contain absolute paths, sizes and SHA-256 values. A NAND record additionally contains a sorted per-file inventory. Its tree hash is SHA-256 over UTF-8 canonical JSON of that list using sorted keys and compact separators.

The NAND inventory accepts at most 150,000 regular files. This bounded limit accommodates the upstream N45AP prepared release, which has about 133,000 page files; it does not relax symlink rejection or the 32 MiB manifest-size limit. Inventorying and copying a tree of this size can take minutes and requires space for a complete private work copy.

The directory digest covers relative names, byte sizes and file contents. It intentionally does not establish complete filesystem metadata preservation, ownership, extended attributes, hard-link topology or empty-directory identity. It suits the selected reference's directory input, not arbitrary archival reconstruction.

Verification detects changed, added or removed files and mismatched size or inventory. It does not certify that an artifact belongs to the supplied OS label. A user can label synthetic bytes `4A102`; the tool records the label and still reports that boot compatibility and Apple authenticity are unverified.

## Writable runs

`prepare-run` re-verifies every input, checks the proposed destination and executable, creates a new private directory, copies all input roles and verifies the copies. The generated QEMU command references the work copies only. This avoids relying on generic snapshot flags for a reference device that performs direct NAND file I/O.

The command is stored as an argument array plus a quoted shell preview. QEMU property paths reject commas and control characters because shell quoting alone does not escape QEMU's own property syntax. The generated script is not executable by default and the tool never invokes it.

The operation requires enough free space for full copies plus a conservative margin. It does not use reflinks, deduplication or a custom copy-on-write format. Failed preparation leaves a failure marker for inspection; it does not attempt a launch. Existing run directories and evidence-output files are not silently overwritten.

## Local-trust boundary

These tools are intended for locally controlled directories. Rejecting direct symlinks is useful input hygiene, but it is not a complete defense against malicious concurrent filesystem replacement or every parent-path race. Do not run them as root on directories writable by untrusted users. The parser suite is not a proof of robustness against every malformed binary.

Manifests contain local absolute paths and may expose usernames or directory structure. Keep them under ignored work directories. Scrub private paths and proprietary bytes before attaching evidence to an issue. Hashes alone may still identify a firmware artifact; decide what is appropriate to publish.

## Future storage model

Choose and document one abstraction per experiment: raw NOR, raw NAND with spare/OOB data, translated block device, filesystem image, or substituted host-backed disk. A result using one abstraction must not be labeled as complete emulation of another.

A durable snapshot system needs a journaled or atomic generation switch, a consistent CPU/device/storage boundary, recovery after interrupted writes and explicit base-image identity. Before implementing it, reproduce the reference's persistence behavior and test loss of power at each commit step using synthetic images. Version 0.1.0 has isolated copies, not durable guest snapshots.
