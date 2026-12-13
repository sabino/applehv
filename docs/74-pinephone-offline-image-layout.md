# 74. PinePhone offline disk image layout

This chapter records an original host-side layout tool for the saved HFS root,
data volume and a FAT boot volume. The builder creates a fresh regular file
under `work/`; it does not write a block device, mount filesystems, or claim
that the assembled image boots. It rejects an existing output directory and
records input, copy, readback and whole-image SHA-256 values in
`manifest.json`.

## Layout

The disk uses 512-byte sectors and a standard protective MBR/GPT. GPT entries
are at LBA 2, while the first partition begins at LBA 2048 (1 MiB). The three
partition ordinals are fixed:

| Ordinal | BSD name | Contents | GPT type |
| --- | --- | --- | --- |
| 1 | `disk0s1` | Raw HFS+/HFSX root | Apple HFS |
| 2 | `disk0s2` | Raw HFS+/HFSX data | Apple HFS |
| 3 | `disk0s3` | FAT boot files | Microsoft Basic Data |

Every partition begins on a 1 MiB boundary. The boot partition has GPT
attribute bit 2 set, the legacy BIOS bootable flag, so U-Boot distroboot can
select it with `part list ... -bootable`. U-Boot documents both this attribute
and the `bootable` partition-layout option in its
[GPT guide](https://github.com/u-boot/u-boot/blob/v2026.01/doc/README.gpt).

Allwinner's U-Boot documentation says ARM64 BootROMs check sector 256 (128
KiB) after the traditional sector-16 (8 KiB) location; 128 KiB lies outside
the GPT metadata region. The optional `--bootloader` input is therefore copied
at byte 131072. The builder requires an eGON `eGON.BT0` signature at offset 4,
checks the declared length and U-Boot checksum stamp, and limits the input to
the free space before partition 1. This follows the pinned
[U-Boot v2026.01 Allwinner instructions](https://github.com/u-boot/u-boot/blob/v2026.01/doc/board/allwinner/sunxi.rst)
and [eGON packer](https://github.com/u-boot/u-boot/blob/v2026.01/tools/mksunxiboot.c).
Those sources also make clear that the integrated U-Boot image includes more
than an SPL header; a checksummed eGON payload by itself is not evidence of a
usable boot chain.

The default image size is 1 GiB. `--card-bytes` also accepts an exact
sector-aligned capacity of at least 64 MiB, so a later image can match the
eMMC user-area size without rounding to a power of two. Explicit capacities
are checked against all three volumes and backup GPT space. The GPT first
usable LBA is 2048, reserving the entire first MiB for boot code and metadata.
The initial planned layout uses the existing
280 MiB root volume, a separately prepared 512 MiB data volume and a 128 MiB
FAT partition, which fits in the default image with alignment space.

## Build

Supply prepared raw volumes and a FAT filesystem image. The optional bootloader
is a host input file, not a command to install it onto a physical card.

```sh
python3 scripts/build_pinephone_standalone_image.py \
  --root-hfs work/prepared/root.hfs \
  --data-hfs work/prepared/data.hfs \
  --boot-fat work/prepared/boot.fat \
  --out work/pinephone-offline-image-001

# Optional after a reviewed bootloader artifact is available:
python3 scripts/build_pinephone_standalone_image.py \
  --root-hfs work/prepared/root.hfs \
  --data-hfs work/prepared/data.hfs \
  --boot-fat work/prepared/boot.fat \
  --bootloader work/prepared/u-boot-sunxi-with-spl.bin \
  --out work/pinephone-offline-image-002
```

With no bootloader, the manifest status is `storage_layout_only`. With the
optional eGON image, it is `boot_artifacts_present`. Both cases keep
`standalone_boot_claim` and `apple_os_booted` false. The FAT partition is
bootable-marked but its files and any boot script still require separate
inspection and a bounded boot test. A physical eMMC write is outside this
builder's behavior.

## Validation

Synthetic tests cover HFS+/HFSX, FAT geometry, GPT CRCs and ranges, the three
partition ordinals, bootable attribute, byte-exact input copies, deterministic
GUIDs, eGON offset/checksum/size controls, readback hashes, symlink rejection
and no-overwrite behavior. They use generated fixtures; no Apple files or
physical storage are part of the test.

The previous 8 KiB SD FEL-entry slot remains a separate recovery path described
in [chapter 63](63-pinephone-fel-iteration.md). This image uses the ARM64
128 KiB BootROM location and preserves GPT metadata; it does not incorporate
or replace the temporary FEL SD stub.
