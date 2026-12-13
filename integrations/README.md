# External source integrations

The projects in `vendor/` are ordinary local Git clones, not submodules. They
are excluded from the AppleHV Git tree so build products, private run data and
third-party history do not enter the scaffold. Local implementation changes
are preserved here as tracked patch series. `sources.json` records each clone
URL, upstream base commit, observed local commit, resulting Git tree and patch
SHA-256 values. A replayed commit may have a different hash because its
committer differs; its tree must match exactly.

| Source | Upstream base | Local implementation | Checkout |
| --- | --- | --- | --- |
| devos50/qemu-ios, iPod touch 1G | `501c85c4f8a3503965e38d5d4f30a02c4bc9171c` | `0f037d6cdd42c7beadb8e626d47ccba522ee0ce7` (55 patches) | `vendor/qemu-ios` |
| devos50/generate-ipod-touch-1g-nand | `7bda431b215f8282d8ec7d6326dc40bbc4f63299` | `e5cccc915ac2823b3fb8745c7eb4b0c53bf9eafa` (1 patch) | `vendor/generate-ipod-touch-1g-nand` |
| planetbeing/xpwn | `20c32e5c12d1b22a9d55a59a0ff6267f539b77f4` | `1d6e718fe8a7487ae32ce4de1822774689bf3961` (1 patch) | `vendor/xpwn-tools` |
| devos50/qemu-ios, iPod touch 2G | `328815631bd1f5ed388c2dc3393ab030fa8725ac` | same | `vendor/qemu-ios-2g` |
| devos50/qemu-ios-generate-nand | `10f542fe700def613b8fc58a3719f4281802b971` | same | `vendor/qemu-ios-generate-nand` |
| devos50/qemu-ios-generate-nor | `12c846dcee8ad5c2935370ee48559b82b42249a2` | same | `vendor/qemu-ios-generate-nor-1g` |
| Apple IOStorageFamily 1.5.2 (`IOStorageFamily-89`) | `e34c48dcd1240b0dd0f6461585893ffda3655af0` | same; reference only | `vendor/iostoragefamily-1_5_2` |
| j0shua-SYSON/S5LBox | `6f203ba550b49afadee008c7eb55373a838eed33` | same | `vendor/s5lbox` |

The lock file is authoritative for full URLs, tree hashes and patch names.
These commands operate on one named source at a time:

```sh
python3 scripts/external_source.py verify qemu-ios
python3 scripts/external_source.py clone qemu-ios   # network; new checkout only
python3 scripts/external_source.py replay qemu-ios  # existing checkout at pinned base
```

`clone` fetches the pinned base, then applies the patch series on a local
`applehv/replayed` branch. `replay` refuses tracked changes or an unexpected
base, and `clone` refuses an existing destination. Neither deletes untracked
files. The original local branches remain ordinary branches in their clones.
Build the selected source using its own instructions and
[the QEMU integration guide](../docs/12-qemu-integration.md).

The top-level MIT license applies to original AppleHV code. The tracked patch
series modify third-party projects and retain their respective upstream
licensing boundaries. Apple IOStorageFamily is APSL 2.0 and is kept as an
ignored reference checkout, with no Apple source copied into the MIT tree.
QEMU and its components have their own notices; the
S5LBox CPU renderer imported into the QEMU patch series carries its MIT
notice. XPwn has a GPLv3 license. The NAND generator does not provide an
explicit repository license in the pinned checkout; do not infer one from this
project. Review these terms before redistribution. No Apple firmware or
firmware-derived content belongs in this directory.
