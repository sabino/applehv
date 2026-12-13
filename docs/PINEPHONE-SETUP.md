# Preparing iPhone OS for the original PinePhone

The physical reference is a PinePhone 1.2a with an Allwinner A64, Tow-Boot
2023.07 007 in eMMC boot0 and a separate working Jumpdrive recovery microSD.
The PinePhone Pro has different hardware. The installed phone reached the
[3.1.3 Camera and cold-start milestone](../validation/pinephone-owner313-daily-2026-10-07.json).
Reproducing that installation from scratch still needs boot payload builders
and a physical recovery rehearsal. **Writing an eMMC image can destroy the
existing system and data. Keep this candidate offline.**

## Inspect the inputs

From the repository root on Linux, use Python 3.11 or newer with assertions
enabled. These commands inspect the profile list and local files without
fetching firmware or touching a device.

```sh
python3 scripts/prepare_public.py profiles
python3 scripts/prepare_pinephone.py plan
```

The menu selects iPhone 3.1.3 (7E18) after 12 seconds. Keys 3, M and N
select 3.1.3, iPhone 1.1.4 and iPod touch 1.1.4 respectively. R selects
Jumpdrive. All three guests are required for this menu. The plan lists each
missing or mismatched boot file against [the recorded pin set](../specs/daily-boot-files.json).
On a new checkout all 45 are expected to be absent.

## Prepare the filesystems

Install Git, CMake, Make, a C compiler, patch, OpenSSL with development files,
zlib, libpng, libxml2, bzip2 development files and 7-Zip with DMG support.
The image step also needs dosfstools and mtools. Use a private Linux filesystem
with room for the firmware, source checkouts and several GiB of working files.

```sh
python3 scripts/prepare_pinephone.py seed --profile all
```

For a single firmware use `--profile iphone-3.1.3` (the default),
`--profile iphone-1.1.4` or `--profile ipod-1.1.4`. Choose a single run
or the all-profile run. Existing seeds are preserved and stop a repeated run.
To supply an IPSW locally first use the [extraction options](PUBLIC-REPRODUCTION.md)
in the standard work directory. The seed command reuses verified extractions,
fetches pinned sources, builds the HFS tools and creates separate private data
volumes. Use `--hfs-archive PATH` to supply the pinned formatter source archive.
The 7E18 root copy selects software rendering in SpringBoard's launch plist.
Its entire HFS digest must match the recorded physical root. The new data
volumes have no owner photos, pairing material or accepted setup state.
The initial 7E18 preferences can differ from the English research handset.

## Assemble an offline candidate

For a portable layout, use the keys under `files` in the manifest as paths
beneath `work/boot-inputs/`. Place the selector in `selector/`, the three
recovery files in `jumpdrive/` and all three daily directories in `profiles/`.
Run this first to list the exact paths and missing tools.

```sh
python3 scripts/prepare_pinephone.py plan --boot-tree work/boot-inputs
```

Only proceed if both `missing_or_changed` and `assembly_tools_missing` are
empty and all three seeds exist. The boot directory must contain regular files
without symlinks. The assembler checks size and SHA-256 and regenerates
`boot.scr` itself. Without `--boot-tree`, the historical paths in
`source` are relative to `work/` or a private directory supplied with
`--parents` beneath it. The [source map](PUBLIC-REPRODUCTION.md) describes
which earlier stages still depend on historical builds. No Apple payloads,
device readbacks or firmware keys are included in Git.

```sh
python3 scripts/prepare_pinephone.py image --boot-tree work/boot-inputs --sectors 61071360 --out work/emmc-candidate
```

The number above is the research handset's user-area sector count. Use the
exact count of 512-byte sectors for the intended medium. The assembler
creates a new sparse regular file, regenerates the production router without
an experimental trial, packs and reads back FAT, and verifies both GPT copies
and all five partition hashes. The outputs are `emmc.img` and `layout.json`.
The GPT follows the [recorded geometry](118-ahvboot-growth-review.md).

| Entry | First sector | Contents |
| --- | ---: | --- |
| 1 | 2,048 | iPod touch root |
| 2 | 575,488 | iPod touch data |
| 3 | 1,624,064 | 1 GiB AHVBOOT with selector, profiles and recovery |
| 4 | 4,194,304 | 1 GiB reserved iPhone 1.1.4 disk with its own GPT |
| 5 | 6,291,456 | 1 GiB reserved iPhone 3.1.3 disk with its own GPT |

The assembled file excludes hardware boot0 and boot1. No bootloader is
installed. The generated router, fresh data seeds and complete image still
need validation together. The separate [installed-device staging procedure](119-pinephone-emmc-boot.md)
assumes an existing layout and a verified rollback. It cannot provision a
blank phone. Before a fresh physical install, verify the recovery SD, identify
the exact eMMC independently, make and verify a complete offline backup, and
demonstrate restoration. No raw-device write is performed by this workflow.
