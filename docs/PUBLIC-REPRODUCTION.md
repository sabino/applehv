# Reproducing the PinePhone port

Start with the [three-profile preparation guide](PINEPHONE-SETUP.md) for the current offline workflow.

This is the public source and verification path for AppleHV. It describes the
accepted PinePhone 1.2a experiments as of 7 October 2026. The primary guest is
iPhone OS 3.1.3, iPhone1,1 build 7E18. The original 1.1.4 iPhone and iPod
profiles are retained as comparison and recovery controls. A source checkout
does not contain an Apple operating system, a ready-to-flash image, or the
owner's device-specific rollback data.

## What has run

The physical phone boots adapted XNU and original 7E18 userland to a lock and
home screen. Touch, Home and Power input, battery/charging, display, Camera
preview, shutter, saved photos reopened after a cold boot, and clean Power-slider
shutdown have owner observations and recovery records. A bounded USB trial
passed pairing, device information, syslog, AFC photo retrieval and a read-only
ifuse media mount after one phone-side disconnect/reconnect. The successful
no-host-restart path has one physical boot. The phone was returned to Jumpdrive
and protected storage checks passed. See [current trial result](UNATTENDED-REPORT.md),
[owner checks](OWNER-TODO.md), and [validation receipt](../validation/pinephone-usb-phone-reconnect-2026-10-07.json).

USB networking, audible playback, Wi-Fi, cellular/modem, stock rotation,
graphics acceleration, full suspend/resume, broad app compatibility and a
repeatable clean USB lifetime remain open. The 3.1.3 daily menu profile has
accepted Camera and shutdown, while this USB result belongs to a bounded
RAM-copy-on-write trial. The 1.1.4 daily menu hand checks and ordinary stock
restart remain pending. Read [project status](51-project-status.md) and
[remaining owner checks](OWNER-TODO.md) before interpreting a test result.

## Inputs and provenance

Run `profiles` to list all choices. The default is `iphone-3.1.3`, the most
complete accepted physical port. Select `iphone-1.1.4` or `ipod-1.1.4`
explicitly for the legacy comparisons. Inspect the plan before fetching its
original IPSW.
The command verifies the complete size and SHA-256 against the recorded input;
it saves the archive only beneath the ignored work directory.

```sh
python3 scripts/prepare_public.py profiles
python3 scripts/prepare_public.py plan --target emmc
python3 scripts/prepare_public.py fetch --target emmc
python3 scripts/prepare_public.py extract --target emmc
python3 scripts/prepare_public.py sources
python3 scripts/prepare_public.py tools
python3 scripts/prepare_public.py userland
```

Select `--target sd`
to inspect SD status. That target has no accepted physical iOS installation.
The `extract` command retrieves the published build-specific key page, writes
the response with mode 0600 under ignored `work/`, decrypts the components and
root image, expands the HFS volume, and checks the complete root and kernel
hashes against this project's recorded outputs. It never writes a device.
It needs OpenSSL `libcrypto` and `7z` with DMG support. An existing IPSW can be
given with `--ipsw`; offline key-page JSON responses can be given with
`--key-source` and (for 1.1.4) `--aes-source`. Put `--work-dir` on a volume
with several gigabytes free, and keep that directory private.

The same public profile names are accepted by the production and daily profile
composers. Their historical internal names and visible selector keys are:

| Public choice | Internal profile | Menu key | Default |
| --- | --- | --- | --- |
| `iphone-3.1.3` | `iphone313` | `3` | Yes |
| `iphone-1.1.4` | `m68ap` | `M` | No |
| `ipod-1.1.4` | `n45ap` | `N` | No |

The existing visible selector already defaults to 3.1.3 after twelve seconds;
the public CLI now makes the same choice when `--profile` is omitted. Selecting
a firmware profile does not bypass the exact input, activation, boot-profile
or physical recovery checks for that profile.
`tools` builds `hfsplus` from the pinned xpwn checkout into ignored work.
`userland` extracts and checks the exact local activation inputs from the raw
HFS image using that tool. For either 1.1.4 profile it yields lockdownd,
SpringBoard and libSystem; for iPhone 3.1.3 it yields lockdownd and
SpringBoard. The two 1.1.4 roots contain byte-identical copies of these three
userland files; their complete hashes were checked in both extracted images.
The `emmc` plan warns that a future installation can delete existing phone
data. No automatic disk write is exposed by this entry point.

Obtain firmware yourself and keep every original and derivative under ignored
`work/` or `firmware/`. Record the source URL, size and SHA-256 of each original
before processing. The archived 7E18 inspection records the official iPhone1,1
3.1.3 IPSW URL and its expected size and hash in [chapter 103](103-iphone-3.1.3-and-boot-selector.md).
Use only the exact firmware build for the selected profile. Preserve an immutable
copy of each original. Keep keys and decrypted data out of logs and Git. The
1.1.4 input and 3.1.3 root/kernel hashes in chapter 103 are comparison
fingerprints, not downloadable artifacts.

The original 3.1.3 extraction in that chapter used a private decoder to handle
the IMG3 final encrypted block and the root DMG. The tracked
`applehv/private_firmware.py` now performs that extraction from the original
IPSW and published keys. On 9 December 2026, fresh local extractions of all
three recorded IPSWs (iPhone1,1 7E18 and 4A102, iPod1,1 4A102) matched each
recorded raw HFS and kernel SHA-256.
The currently tracked S5LBox `fwimport` can return success after a failed root
extraction and produces different trailing kernel and device-tree bytes; do not
substitute its output without complete hash verification.

## Source and host checks

Use a Linux host with Python 3, CMake, a C17 compiler and the toolchain
required by the individual ARM builders. Begin in the repository root.

```sh
python3 scripts/prepare_public.py sources
make test
python3 scripts/audit_repo.py
python3 scripts/check_public_release.py
python3 scripts/build_pinephone_activation_patch.py \
  --out work/public-setup/activation-transaction-check
```

The `sources` command clones missing pinned sources and replays each tracked
patch series, then checks the resulting Git tree. It refuses a mismatched or
locally modified source checkout. On the current checkout, all eight external
sources match their pinned trees, including 55 QEMU patches, one NAND-generator
patch and one xpwn patch. A fresh clone/network run has not yet been checked.
The pinned source revisions and patch replay are in
[integrations](../integrations/README.md). The activation builder checks only
the generic transaction object and requires Clang and llvm-nm. Give it a new
output directory each time. `make test` covers host fixtures.
The individual [validation reports](19-validation-report.md) distinguish host,
QEMU and physical execution. Run the public release check on the exact source
revision intended for publication, including its history review output. The
check also reads [the reproduction chain](../specs/public-reproduction-chain.json)
and exits unsuccessfully while a required stage is missing. Its `incomplete`
result means the tracked source has not yet reproduced an accepted boot profile
from an original IPSW; it is not a finding that the current files are unsafe.
Inspect the reported private paths in Git history before any public push.

The 7E18 runtime activation binding is now tracked as original C source in
`platform/native/pinephone-xnu-compat/activation_bindings_7e18.c`.
`scripts/build_public_activation_7e18.py` takes a locally extracted
SpringBoard, lockdownd, and checked parent boot profile. It derives the
SpringBoard state guard from its exact Mach-O data segment inside the private
output directory, then builds and integrates the runtime-only module. On the
archived 7E18 inputs, the generated kernel, module and device tree match the
previous private activation profile byte for byte. This verifies that
transformation; constructing its parent boot profile from a clean checkout is
still open. The generic activation transaction builder above remains a
separate test.

The 4A102 runtime activation binding is now tracked as original C source in
`activation_bindings_4a102.c`. The companion
`scripts/build_public_activation_4a102.py` reads libSystem, lockdownd and
SpringBoard from the user's extracted 1.1.4 root, maps three exact guard
ranges through their Mach-O segments, checks complete file and guard hashes,
and writes a private generated header before compiling. On archived inputs,
it built a candidate whose kernel and guarded boot script match the earlier
private candidate. Its module and display payload differ from that earlier
build; the recorded activation header and current header have different
hashes, and the build objects also differ. This candidate needs QEMU and
physical validation before it can replace the accepted module. Do not treat
either binding as compatible with another build.

## Exact profile composition from local inputs

The original final production and daily-profile transformations are tracked
in `scripts/compose_public_production_profile.py` and
`scripts/compose_public_daily_profile.py`. Both require parent profile
directories with manifests and complete file hashes; they put all generated
payloads under ignored work. The 7E18 parent comes from the earlier Stage 4
and owner-feedback chain. The 4A102 parents come from the manual Camera/halt
and legacy timer chains. The daily composer accepts explicit replacement
payloads for the accepted 7E18 Camera/input and M68 Camera/timer updates.

Using the historical local parents, both scripts regenerated every payload
and guarded U-Boot script in the three archived daily profiles byte for byte.
This tests the final composition logic, not the missing upstream parent build.
The parent manifest hash is a required argument so a different local profile
cannot be silently substituted. An older N45 parent manifest lacks a complete
file inventory; that input also needs a locally supplied `--parent-file-lock`.

The earlier partition policy integration and first 7E18 physical-profile
assembly are now source files in `scripts/build_public_partition_profile.py`
and `scripts/build_public_phone_profile_7e18.py`. They accept explicit parent
paths under ignored `work/`, verify recorded hashes and write new private work
outputs. The partition builder takes `--build`, `--base`, `--original` (the
locally extracted kernel Mach-O) and `--out`. The phone-profile builder takes
`--base`, `--cpu`, `--recovery`, `--storage`, `--accepted` (a checked local board
asset profile) and `--out`. These source ports have been reviewed for public
paths and firmware bytes, but were not rerun after relocation. Their required
parent payloads are still produced by earlier ignored builders, so they do not
close the full chain.

The first 7E18 kernel and device-tree integration is tracked separately in
`scripts/build_public_313_early_port.py`. It takes a locally extracted
`--kernel` Mach-O, `--tree`, checked `--bootargs`, a new `--out` directory and
an explicit `--phase` from `console1` through `timer6`. It reads only the
required symbols from the user's kernel at build time; no extracted symbol
table is stored in Git. These phases were diagnostic steps toward the later
profile, not independent accepted phone configurations. This source port has
not been rerun after relocation.

The next QEMU-only parents are tracked in `scripts/build_public_313_storage.py`
and `scripts/build_public_313_aes.py`. The storage builder takes the exact
extracted 7E18 `--original` kernel, a `timer6` `--base`, a locally made
sector-aligned `--root-card`, and a new `--out` beneath ignored `work/`. It
compiles the tracked read-only MMC nub and original integration glue in
`platform/native/pinephone-xnu-storage/public_storage_bindings.c.in`. The AES
builder takes that storage output as `--base`, the same `--original`, a
`--crypto-build` directory produced by `scripts/build_pinephone_xnu_crypto.py`,
and a new `--out`. Its original glue is tracked in
`platform/native/pinephone-xnu-crypto/public_aes_bindings.c.in`. Both builders
check exact-build input and parent hashes and write private reports. They were
ported from the archived `storage4` and `aes5` experiments without rerunning
them. Their QEMU-only power and read-only storage assumptions are explicit;
they do not produce an accepted physical profile. The later Stage 4 and
early Camera and input parents still need public construction steps.

`scripts/build_public_313_stage4_profile.py` ports the archived Stage 4
display/input composition. It takes checked `--base`, `--reference`,
`--combined`, `--input`, `--display` and `--command-source` paths and a new
`--out` directory, all under ignored `work/`. The historical kernel, module,
tree, storage and policy hashes remain guards in that source. It has not been
rerun after relocation. The normal AHVBOOT, SWP relink, display and input
parent builders remain earlier missing links. For the later archived
`input-phone16` variant, pass `--touch-replay-accepted` to retain its historical
touch-transport manifest field; this records earlier evidence and does not
qualify a new physical run.

The input merge in `scripts/build_public_313_stage4_input.py` reads a locally
supplied stock 7E18 `--stock-tree` and accepted M68 `--calibration-tree`, plus
the checked `--input`, `--base` display and `--original` parent directories.
It adds the original buttons and SPI touch nodes while taking the Z2
calibration property only from the private local input. The merged tree and
report stay beneath a new ignored `--out` directory. This source port has
not been rerun; the calibration bytes are not in Git.

`scripts/build_public_313_stage4_display.py` takes a checked 7E18 `--base`,
the hash-pinned extracted `--stock-tree` and a new private `--out` directory.
It compiles the tracked display adapter, checks the original framebuffer
method slots, and adds only the selected CLCD node. Choose the archived
`--parent` layout explicitly. The source port has not been rerun; its normal
SWP relink parent still depends on earlier private builds.

The two-call SWP relink itself is tracked as
`scripts/build_public_313_swp_relink.py`. It checks the archived CPU ELF,
prior SWP link report and objects, base policy/module and boot raw input,
then requires the new link to differ at only the two recorded call words.
All generated objects and reports remain under ignored `work/`. This source
port has not been rerun; producing the prior SWP objects and normal AHVBOOT
parent from public source is still open.

`scripts/build_public_313_camera_input.py` ports the archived clean,
home/power and native-halt input builds. It takes a checked 7E18 base, original
kernel, Camera report and output directory under ignored `work/`. Select
`--mode clean`, `--mode home-power` or `--mode native-halt`; the latter also
requires a checked `--poweroff-parent`. The original exact-build native input builder remains the
implementation. `scripts/build_public_313_camera_profile15.py` composes the
archived upright Camera profile from explicit checked parent, old/new input
and old/new Camera directories. Neither source port has been rerun after
relocation. The earlier Camera and input parents still need public builders.

`scripts/build_public_313_clean_preview.py` ports the profile-13 composition
from an explicit long-run parent, old/new input, clean Camera and kernel JPEG
build. `scripts/build_public_313_persistent.py` then takes that checked
profile-13 parent plus the original and bounded-data storage outputs and
produces profile 14. It checks the archived manifest hashes, source reports
and exact storage bytes before changing only the reviewed data-write fields.
Its historical owner authorization text was replaced with a local review
requirement in the private output manifest. Neither script has been rerun
after relocation; their earlier input, Camera and long-run parents remain
missing from public source.

These four successive Camera/persistence composers default to the archived
parent-manifest hash. For a freshly generated parent, pass its locally recorded
SHA-256 with `--parent-manifest-sha256`; every listed payload is then checked
against that manifest before any copy. The manifest itself can contain local
source paths, so its hash may differ across fresh checkouts even when payload
bytes match.

`scripts/build_public_313_longrun_watchdog.py` ports the first long-run
change: it checks a Stage 4 phone profile and replaces its timed watchdog
arming commands with explicit register clears. `scripts/build_public_313_longrun.py`
ports the subsequent change: it checks that watchdog-off parent and exact
storage bytes, then replaces only the delayed BSD reboot call with the storage
bootstrap. Both scripts accept a fresh `--out` beneath ignored `work/` and
default to the archived parent hashes, with explicit hash arguments for a
newly built parent.
Their `--source` paths are private work directories. The activation integration
itself is tracked in `build_public_activation_7e18.py`, but its Stage 4 input
and display parents still need public builders. These ports have not been
rerun.

The final Camera/halt composition from the archived profile-16 preparation is
also tracked as `scripts/build_public_313_camera_halt.py`. It takes explicit
`--parent`, `--old-input`, `--new-input`, `--old-camera`, `--camera` and `--out`
directories beneath ignored `work/`, checks the exact profile-15 manifest and
referenced reports, and applies only the recorded kernel, timer and Camera
payload deltas. This source port has not been rerun. The profile-15 and input-8
source steps above still depend on earlier missing parents, so this does not
reproduce the accepted physical profile from an IPSW on its own.

The later 7E18 driver-layout assembly is also tracked in
`scripts/build_public_313_trial5.py`. It takes explicit `--feedback-root`,
`--normal-root`, `--trace-output`, `--camera-root` and `--out` paths beneath
ignored `work/`. Its original source is preserved in the historical private
work tree; the public source port has not been rerun. It still needs the
normal-restart, input, camera and trace parent builds to be recreated from
tracked source.

The final-restart parent is tracked in
`scripts/build_public_313_restart_profile.py`. It takes an accepted 7E18
parent, the original extracted kernel, a checked input-builder argument file,
the baseline input kernel, an EL2 reset build directory and a new output
directory under ignored `work/`. Its `--mode normal` matches the parent used
by the later driver-layout step; `--mode trial` keeps the diagnostic route
separate. The source was ported without rerunning it, and its input argument
file and accepted Camera/halt parent still need public builders.

For 4A102 M68, `scripts/compose_public_m68_manual_halt.py` now carries the
source-only step that copies a checked manual Camera parent, substitutes the
checked halt kernel and timer, and emits a private manifest. Its `--manual`,
`--halt` and `--out` paths must be beneath ignored `work/`. It has no device
access. Recreating either input from the IPSW remains open; the source port
has not been rerun.

The accepted M68 Camera source inputs checked by
`scripts/build_pinephone_m68_manual_camera.py` are now tracked in
`platform/native/pinephone-xnu-input/m68-camera22/`. The builder resolves the
archived work paths to these byte-identical source copies from a fresh
checkout. It still requires a locally supplied accepted Camera report and
profile, both checked by their recorded hashes, before rebuilding the original
module and linking the manual-input version. The accepted parent profile
builder remains to be ported; this source change has not been rerun.

The N45 4A102 COW trial builder is tracked as
`scripts/build_public_n45_cow_trial.py`. It requires checked local `--accepted`,
`--cow-storage`, `--halt`, `--watchdog` and `--stall` parent directories and a
new `--out` directory, all beneath ignored `work/`. A historical native stub
literal was replaced by a hash guard in this source port. Its parent builders
and the later accepted N45 production path remain to be recreated from public
source; the port has not been rerun.

For a 7E18 data volume, `scripts/prepare_public_hfs_tools.py` fetches the
recorded open-source HFS formatter/checker archive, verifies its hash, applies
the tracked Linux patch and builds the tools inside ignored `work/`. Then
`scripts/prepare_public_data_7e18.py` takes `--source` pointing to the
verified 7E18 raw HFS root, `--formatter`, `--fsck`, `--hfsplus` and a new
`--out` path under ignored `work/`. It reads the stock `private/var` metadata
and contents locally, creates a separate 512 MiB data volume, corrects the
recorded timezone symlink mode in a work copy and checks the result. The
read-only HFS metadata reader is tracked as `applehv/hfs_volume.py`. The
generated archive, catalog report and data image remain private. These source
ports have not been rerun; 4A102 data acceptance and complete boot-file
assembly remain open.

`scripts/prepare_public_boot_fat.py` can package a private, already assembled
boot-file tree into a new 1 GiB FAT32 regular file and verify every file by
readback. It needs `mkfs.fat`, `fsck.fat` and the `mtools` `mmd`/`mcopy`
commands. This source port has not been run; `mtools` was unavailable on the
review host. The new offline assembler creates the boot tree from 45 pinned local files. Rebuilding all of these from a clean checkout remains open.

`scripts/prepare_public_data_4a102.py` carries the recorded blank 1.1.4 data
directory seed in `specs/guest/legacy-data-seed.json`. It requires an exact
locally extracted iPhone or iPod 4A102 `--root` HFS plus the HFS tools, and
creates a new 512 MiB private HFS data file. The source preserves the
historical ownership and modes and contains no activation record. The earlier
QEMU seed used a 64 MiB volume; this larger offline source port has not been
run or accepted on a physical device. Setup and activation state need their
separate guarded local steps.

The historical ignored inputs still needed for the accepted profile chain are:

| Ignored local artifact | Why it is needed |
| --- | --- |
| `work/owner-feedback-20261005-001/profile-trial5/` | 7E18 kernel, initializer and native modules before production routing |
| `work/owner-feedback-20261005-001/m68-manual-halt-profile2/`, `live-boot-files/native/`, `n45-halt2/kernel.bin` | Earlier 4A102 M68/N45 payloads and halt change |
| `work/queued-candidates-20261006-001/{m68,n45}-production-timer1/` | Production timer payloads and build reports |
| `work/emmc-boot-20261006-001/iphone313-emmc-camera-adopt1/`, `work/daily-profiles-20261007-001/m68-camera-adopt3/` | Final Camera, input, audio and timer replacement payloads |
| `work/m68ap-activation-20260930-001/bindings.c` | Historical 4A102 integration and extracted guards; original integration is now tracked, while the guards are generated privately |

These directories are historical evidence and private generated inputs. Their
scripts' final production and daily composition logic has been ported above.
Selected original source scripts from this accepted chain are also preserved
under [`historical/build-sources/`](../historical/build-sources/README.md),
with source and snapshot hashes. They are archival recipes and still refer to
private parent outputs; no generated parent build or extracted firmware is
tracked.
The latest 7E18 Camera input relink is also tracked as
`scripts/build_public_313_camera_adopt_input.py`: it takes the accepted input
parent, the final Camera report and payload, rebuilds the accepted input
byte-for-byte, then checks that only the two guarded MOVW words change. Its
new output stays under ignored `work/`. The accepted input parent and final
Camera payload still require earlier build steps; this source port has not
been rerun after relocation.
The tracked composers replace the logic in the ignored
`build_production313_v2.py`, `build_legacy_production.py`, and
`build_daily_profiles.py`; the tracked activation builders replace the logic
in the ignored `build_runtime.py` and `build_private.py` while deriving guards
from local binaries. The earlier 7E18 builders now tracked above still depend
on intermediate parents made by ignored scripts, including the accepted
Camera/halt parent, input build and reset trace. The first four owner-feedback
trial builders were diagnostic alternatives, not parents of trial 5. The 4A102
manual Camera/halt and timer chains
likewise have earlier ignored builders under `work/owner-feedback-20261005-001/`
and `work/queued-candidates-20261006-001/`. Those transformations have not yet
been made reproducible from the three IPSWs. The raw HFS extraction hashes
therefore do not establish a complete boot profile.

## Historical single-profile layout experiment

This layout lacks the two reserved guest windows. For the daily menu, use the [five-entry layout](PINEPHONE-SETUP.md).

Prepare three regular files from your own inputs: the exact-profile raw HFS
root, a separate writable HFS data volume and a FAT volume containing the
reviewed boot files. Keep the source root immutable. The builder verifies
filesystem geometry, copies each input, reads it back and records hashes.

```sh
python3 scripts/build_pinephone_standalone_image.py \
  --root-hfs work/prepared/root.hfs \
  --data-hfs work/prepared/data.hfs \
  --boot-fat work/prepared/boot.fat \
  --card-bytes 4294967296 --out work/pinephone-offline-image-001
```

The output directory must be new. Inspect its `manifest.json`, the GPT and
every input/output hash. [Chapter 74](74-pinephone-offline-image-layout.md)
defines the partition layout and optional local bootloader input. A generated
image is a storage-layout candidate until its boot files, kernel handoff,
profile and recovery path are validated. The exact 7E18 profile construction
and FAT preparation remain spread across milestone-specific scripts and private
`work/` inputs. A single public build command for the accepted physical image
has not yet been assembled.

## Flashing and recovery method

The accepted daily route uses Jumpdrive, a retained recovery microSD, and the
PinePhone's eMMC. The eMMC hardware boot0 partition contains the retained
Tow-Boot loader. The user area has HFS root and private-data partitions plus
AHVBOOT. SD insertion overrides eMMC boot. The visible selector offers the
3.1.3 and two 1.1.4 profiles and Jumpdrive recovery. [Chapter 119](119-pinephone-emmc-boot.md)
records the installed layout and router, while [chapter 75](75-pinephone-emmc-preparation.md)
records the original eMMC installation and its limits.

The earlier SD work established a recovery/override path and a synthetic QEMU
MMC0 regression. It does not establish a self-contained physical iOS SD image.
An SD-only installer would need its own bootloader handoff, MMC0 root/data
profile, power and write validation, cold-boot test, and recovery readback.

Before any write, identify the phone by its exact USB device identity and
capacity, verify the recovery SD independently, obtain and hash a full readback
of every region that could change, and prove that no host and phone filesystem
mount overlap. Stage to the named partition only after the candidate has passed
offline and QEMU checks. Keep UART capture through the entire boot and return
to Jumpdrive. Afterward, re-read the full affected regions, verify their hashes
against the staging manifest, run read-only filesystem checks, and restore the
host's automount state. The owner-specific staging/rollback sequence is in
[chapter 119](119-pinephone-emmc-boot.md). Its hard-coded device identities,
paths, hashes and installed-profile names are records of one device and must
be supplied afresh for another phone.

There is no public one-command physical flasher or independently tested
fresh-device walkthrough yet. Do not treat `build_pinephone_standalone_image.py`
as a flasher. The accepted eMMC state was produced through staged experiments,
including private readbacks and rollback files, so its exact bytes cannot be
reconstructed solely from this checkout today.

## Release gate

Publish original source, patch series, synthetic fixtures, build instructions
and redacted validation summaries only after reviewing the exact Git tree and
history. Keep IPSWs, decrypted files, kernels, keys, device images, private
photos, raw UART/USB captures, personal identifiers and rollback copies out of
the release. A source audit cannot establish publication rights for every
third-party patch. [Distribution boundaries](17-security-and-distribution.md)
and [external source licenses](../integrations/README.md) need human review.

The remaining engineering deliverables for an exact public reproduction are
the earlier firmware-to-parent-profile builders, QEMU and physical acceptance
of the newly built 4A102 activation module, private-data volume creation, a fresh-device
staging/rollback wrapper, and a walkthrough exercised on a second device or
fully isolated fixture from pristine inputs. Each must emit an input/output
manifest and preserve the accepted recovery route.
