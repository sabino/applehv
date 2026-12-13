# 103. Original iPhone OS 3.1.3 inspection and boot-selector preparation

AHV-033, 2 October 2026. The owner requested complete extraction of original
iPhone OS 3.1.3, comparison with preserved 1.1.4 and a visible OS selector
with a twelve-second automatic choice. The original iPhone product is
**iPhone1,1 / M68AP, 3.1.3 / 7E18**. This inspection does not establish a
PinePhone port or a successful 3.1.3 boot. No phone connection, firmware
execution, staging or flashing occurred in this inspection task. The subsequent
[QEMU entry work](104-iphone-3.1.3-qemu-entry.md) now executes the adapted kernel
through root-device discovery; the historical results below remain unchanged.

The owner explicitly authorized official Apple archive download, published
container keys and an [AGENTS.md exception](../AGENTS.md). All firmware, keys,
decoded pixels and work images remain in ignored private storage. Public
changes contain original tooling, synthetic fixtures and metadata only.

## Preserved inputs and complete extraction

The [official Apple HTTPS archive](https://secure-appldnld.apple.com/iPhone/061-7481.20100202.4orot/iPhone1,1_3.1.3_7E18_Restore.ipsw)
contains 238,319,275 bytes, SHA-256
`ae27cb853cb57ba679f576400bee71ffe689ccd55763383ec8b9c6f422874e4e`.
Both `Restore.plist` and the historical `BuildManifesto.plist` identify 7E18,
3.1.3 and iPhone1,1. The original archive and decoded images are read-only;
all original input hashes match after processing. HTTPS provenance and ZIP
CRC/hash checks are recorded separately from cryptographic signature
authenticity, which was not verified.

The task's private directory is
`work/iphone1,1-3.1.3-7E18-20261002-001/`. It retains:

- All 26 regular ZIP members, their CRC-checked content and SHA-256 inventory.
- All 18 IMG3 DATA payloads: kernel, device tree, two ramdisks, iBoot, LLB,
  iBEC/iBSS and ten boot graphics. Fifteen containers have encrypted keybags;
  LLB/iBEC/iBSS are plaintext. Tags and keybag geometry are inventoried without
  emitting encrypted key material through the public parser.
- Both additional plaintext `89001.0` WTF payloads, 102,400 and 57,344 bytes.
- The complete root HFSX image and complete root/update/restore directory
  trees. Every listed file's size and logical data hash is checked against
  the extraction catalog, including HFS private inode entries. Symlink targets
  are saved as inert regular-file bytes; no guest symlink is followed on the
  host. Original modes and symlink targets remain in the catalog, while full
  ownership, extended attributes, resource forks and hardlink relationships
  remain preserved in the original HFS images.
- All ten iBootIm images as decompressed raw pixels and private PNGs. Their
  dimensions and pixel formats pass bounds, and PNG decode reproduces every
  converted RGBA byte. No Apple graphic is used in the selector.
- The complete 96,100,617-byte ARMv6 dyld shared cache and a checked index of
  273 image records, including aliases for 231 unique header addresses. Every
  indexed header is a 32-bit ARM Mach-O. Cached frameworks are preserved in
  that cache; they were not reconstructed into independent linkable dylibs.

The FileVault transport decoder independently reproduces the root DMG
byte-for-byte. Its SHA-256 is
`d682b5970cf883c6b41f8967d1b45563c82c7411e9a147a79d765874da7f1069`;
the decompressed 433,274,880-byte HFSX has SHA-256
`c3251e7f092c939d5818e92086cb47680981cfb03731de7b55d238c942eb5e82`.
All compressed disk-image block checksums pass. Read-only `fsck_hfs -fn`
returns zero for that root and both 3.1.3 ramdisks.

The preserved 279,535,616-byte 1.1.4 stock root retains SHA-256
`14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90`.
Checker 540.1-Linux exits 8 with 570 missing `HasFolderCount` flags and 141
directory folder-count fields. No repair is applied. These findings are
consistent with the older HFSX metadata/checker differences already recorded
in [the filesystem work](82-pinephone-power-and-hfs-integrity.md); they concern
this preserved archive image, not the accepted physical phone data volume.

## Importer failures and independently verified outputs

The existing S5LBox `fwimport` at local revision
`6f203ba550b49afadee008c7eb55373a838eed33` returns zero even when root extraction
fails. Its stdout explicitly records the failure. Its kernel and tree output
also handle partial AES blocks incorrectly: the final encrypted fragment is
copied through rather than decrypting the whole padded block and then trimming
to the declared DATA length. Independent extraction retains both outputs for
comparison and uses the complete CBC blocks.

The resulting kernel has exactly 7,942,144 bytes and Adler-32 `2671cd74`, both
matching its compression header, with no zero-fill. Its SHA-256 is
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
The importer's output differs in 18 bytes near the end and is not used as the
validated kernel. The corrected tree differs in its final four bytes and has
SHA-256 `e7d96f79f886a71cf92b3eefa57a666edd3da955e767ee1ade68310343717aaf`.
Both trees structurally parse; structural validity alone did not detect the
incorrect final property value.

Published key provenance is recorded privately as a separate third-party
source. The original-iPhone key successfully reproduces the complete root
image. There is no confirmed published-key mismatch. The original importer
failure and the early incomplete checks remain in the retained logs.

The private image decoder reads format declarations from the pinned xpwn
checkout `1d6e718fe8a7487ae32ce4de1822774689bf3961`; that GPL source remains
external and is not copied into the project's MIT code. The public selector
font, icons, policy and renderer are original.

## File and interface comparison

The comparison covers both full extracted catalogs, including private inode
entries, symlinks and localization files. These are path counts, not app counts
or a claim that every listed path represents a unique disk allocation.

| Result | Count |
| --- | ---: |
| 1.1.4 stock root files | 3,281 |
| 3.1.3 stock root files | 12,141 |
| Same path, unchanged content | 1,279 |
| Same path, changed content | 1,034 |
| New file paths | 9,828 |
| Removed file paths | 968 |

The 3.1.3 root has 3,754 directories and 409 symlinks; 1.1.4 has 570 directories
and 90 symlinks. Each ramdisk has 84 files, 53 directories and seven symlinks.
The complete added/removed/changed path lists are in private
`filesystem-comparison.json`. The public catalog comparator never opens a
guest file path and preserves control characters in catalog names as metadata.

Notable changes established directly from the extracted inputs:

- XNU changes from `933.0.0.211` / Darwin 9.0.0d1 to `1357.5.30` / Darwin
  10.0.0d3. Both kernels declare ARM CPU type 12, subtype 6. The raw file entry
  changes from `c00607ec` to `c0069040`; this is an LC_UNIXTHREAD declaration,
  not a complete bootloader register, MMU or security-state contract.
- 9,180 valued symbol names occur in both kernel symbol tables; only five
  retain the same numeric value. This includes constants and must not be read
  as five compatible function bindings. Existing 4A102 exact-address adapters
  cannot be reused by simply replacing the kernel image.
- The prelinked extension list grows from 76 to 103. IOCoreSurface 1.1 is
  replaced in the new kernel list by IOSurface 52.1.26. AppleH1CameraInterface
  changes from 1.0.0d1 to 57.0 and AppleJPEGDriver from 1.0.10 to 1.1.37.
  IOCameraFamily retains the reported 1.0.0 version, which does not establish
  unchanged methods, vtables or request semantics.
- The new userland stores 273 image records in its dyld cache. Camera,
  PhotoLibrary, IOMobileFramebuffer and CoreSurface move to private framework
  paths; IOSurface and Celestial are also indexed. The existing 1.1.4 camera
  surface/JPEG/queue contracts need new exact-build inspection.
- Both original device trees contain 77 nodes. One named `button-wake` node
  disappears and `pram` appears; all 76 matching occurrence-qualified node
  records have at least one property difference. Duplicate
  `flash-controller0` names are retained as separate sibling occurrences.
  These Apple declarations do not describe PinePhone MMIO.
- The stock data mount option changes from `rw,noexec,nodev` to
  `rw,nosuid,nodev`; root remains `hfs ro`. Separate data preparation is
  required. Do not point the new OS at the phone's accepted 1.1.4 data/photos.
- AppStore, VoiceMemos, Web and WebSheet bundles are added. Camera remains
  part of MobileSlideShow; archive extraction does not establish App Store,
  account, telephony or network-service functionality.

The root image is approximately 153.7 MB larger, before separate data storage.
That difference and the new cache must be included in a future isolated storage
layout. No partition resize or physical storage change is made here.

## Visible twelve-second selector

The [original C implementation](../platform/baremetal/boot-selector/README.md)
draws a black/white/blue boot screen at 720×1440. It includes iPhone OS 3.1.3
(ready), M68 iPhone OS 1.1.4, N45 iPhone OS 1.1.4 and Jumpdrive recovery.
Numeric version ordering selects the newest ready OS; equal current versions
prefer M68. The validated 3.1.3 profile therefore wins without changing the
timer policy.

The screen shows the remaining seconds and progress bar. Volume navigation
pauses the countdown and skips unavailable rows; Power confirms. Recovery
remains selectable. Input at the deadline wins over expiry, backward time
pauses automatic boot, and a failed display/input backend returns to recovery.
The backend runner starts the full twelve seconds after publishing the first
frame. The browser uses the same compiled C model and renderer and has no
independent JavaScript selection policy.

The earlier self-contained preview is private
`work/boot-selector-20261002-002/index.html`, with framebuffer and browser
screenshots plus `browser-qa.json`. Desktop and 390-pixel viewport checks pass,
without horizontal overflow. Manual N45 selection and recovery return the
expected IDs; actual elapsed automatic selection is approximately 12.05 s.
The C core also cross-compiles and links as freestanding AArch64 with no
unresolved symbols. Those preview checks remain host evidence.

The subsequent physical integration copies the same menu/run/render sources
into the pinned NuttX PinePhone display build. The backend publishes the
720×1440 framebuffer with cache maintenance, reads Volume through LRADC and
Power through the AXP803 PEK status, and pets a bounded watchdog. It writes a
magic/code/complement/tail record to A64 RTC `GP_DATA_REG0`, then resets into a
U-Boot router. The router validates and consumes the record before loading the
selected guarded profile. A failure record forces one-shot Jumpdrive recovery.
The selector FIT hashes its compressed kernel and board DTB with SHA-256.

An unattended physical run started the visible-menu backend at 6.587 seconds,
selected the 3.1.3 default at 18.636 seconds, reached the 7E18 display path at
23.687 seconds and launchd at 44.974 seconds, then recovered to Jumpdrive at
204.703 seconds. No panic was observed. This proves execution of the physical
menu/default route and recovery contract. It does not independently prove a
human Volume or Power press or provide a photograph of the menu.

## Validation and next acceptance

The original preview milestone passed 47 CTests and 477 Python tests, focused
AddressSanitizer/UBSan checks and browser checks. Current Stage 4 and physical
selector results are recorded in
[Chapter 109](109-iphone313-stage4-and-selector.md) and its
[compact evidence](../validation/pinephone-iphone313-stage4-selector-2026-10-03.json).

The current implementation executes 7E18 in QEMU and on the phone. It does not
infer results from upstream S5LBox. Local activation is limited to private-data
state and exact-build runtime checks; no Apple/carrier service, FairPlay or
signature bypass is used. Remaining menu acceptance is manual Volume/Power
exercise with a panel photograph. The guarded M68/N45 routes, recovery script
and protected region baselines remain installed and hash checked.
