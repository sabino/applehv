# 97. Stock screenshot preference on M68AP

AHV-029 enables the original screenshot path on the separate M68AP data
volume. One physical run saves a valid 320×480 lock-screen TIFF and thumbnail;
automatic extraction produces a PNG with identical pixels. Clean reboot,
data fsck and all nine protected-region hashes pass. The accepted input module
already delivers the screenshot chord; this issue changes no button code.
[Compact evidence](../validation/pinephone-m68ap-screenshot-2026-10-01.json).

## Exact preference and stock save path

The hash-pinned M68AP 4A102 SpringBoard is examined in Ghidra. Its
`userDefaultsDidChange:` function at `00006a58` compares the changed key to
`SBMobileScreenshotr`, then calls `CFPreferencesGetAppBooleanValue` with
that key, application domain **`com.apple.springboard`**, and no validity
output. It stores the boolean at `000aa02b` and logs
`Screenshot pref changed. New value: %s` with ON/OFF. Initialization at
`00005edc` reads the same key/domain, so an offline preference change takes
effect on the next stock SpringBoard launch.

The `ringerChanged:` handler at `0000ba14` requires that boolean and Home
held. It gets the original screen image, flashes the screen and encodes
`public.tiff`. The TIFF destination is derived from `NSHomeDirectory()` plus
`Media/DCIM/999APPLE/IMG_####.TIF`; a thumbnail is also saved. A poster
thumbnail has the fixed path `/var/root/Media/DCIM/.MISC/PosterImage.jpg`.
The working N45 data volume saves its TIFFs beneath `/var/mobile`.
These are observations of the original handler, not replacement screenshot
implementation or a daemon added by this issue. Full decompilation and
binary inputs remain private.

The unchanged [button shortcut](89-pinephone-screenshots.md) supplies Home
down, ringer down, Home release and ringer restoration. It already runs on
the accepted M68 HOME profile. No button remapping, chord timing or native
input-module replacement is part of this fix.

## N45 comparison and isolated M68 preparation

| Item | Working N45 data | M68 data before this fix |
| --- | --- | --- |
| Preference domain | `com.apple.springboard` | Same original reader |
| `SBMobileScreenshotr` | Boolean true | Absent |
| Plist format/path | Binary, `mobile/Library/Preferences/com.apple.springboard.plist` | Binary, same path |
| Mobile DCIM | Owner 501:501, mode 0755, TIFFs in `999APPLE` | Owner 501:501, mode 0700; `.MISC` exists, `999APPLE` absent |
| Root Media/DCIM | Absent | Absent |

The M68 baseline is the clean physical HOME-session data copy with SHA-256
`93c4dea01614b188171e15528463639023d9fba30c70856dc8926a4808fb6993`.
It matches the live phone after the read-only camera trial. N45 data remains
`2e8660cc0e9d6117db7ae29454cbf7b05ddf04bd85283e0776a8a0efc8891f45`.

`seed_pinephone_screenshot_preference.py --prepare-camera-roll` works only
on an isolated 512 MiB regular-file copy. It keeps an exact complete rollback
and the original plist, preserves binary/XML format and unrelated keys,
and enables only the stock boolean. The preference remains 501:501/0600.
It creates missing `root/Media`, `root/Media/DCIM`, root `.MISC` and root/
mobile `999APPLE` directories with ownership 501:501. `.MISC` is 0700;
the other new directories are 0755. Existing mobile directory permissions
and contents are preserved. Directory and plist readback, immutable-source
hashes and before/after read-only fsck must pass before staging.

The reviewed private staging plan confines writes to M68 data sectors
`4743168..5791743`. It writes only changed 16 MiB chunks, checks each original
chunk against the rollback, verifies upload and device readback, and compares
the full final data hash. N45 root/data, M68 root, physical and logical GPT,
AHVBOOT and SD boot are compared independently. The recovery gadget is
detached during writes; host mounts are prohibited. Boot files and the
recovery/default selector are not modified.

Synthetic tests verify both stock plist formats, preservation of unrelated
settings, directory/file/symlink classification, preservation of existing
private DCIM permissions, tar ownership and refusal to overwrite outputs.
The source suite passes 38 CTests and 465 Python tests. The isolated QEMU
gate and physical screenshot/recovery evidence are recorded separately;
host preparation alone does not establish a saved phone screenshot.

## Physical acceptance, 1 October 2026

The unchanged HOME profile is loaded through UART using read-only U-Boot
commands. The SD selector remains `D`; the N45 entry remains the known-good
default. One physical boot records the complete screenshot chord at 71.54 s.
The host requests clean reboot at 91.63 s, BSD shutdown starts at 93.15 s,
`MACH Reboot` appears at 97.17 s and Jumpdrive starts at 110.72 s. There is
no panic. The user reports a temporary pause after the first press, followed
by recovery, unlocking and a second press around reboot. Only one complete
chord and one saved TIFF are observed. The pause duration and cause are
unmeasured; the reboot was host-requested, not an unexplained automatic reset.

The saved files are `/var/mobile/Media/DCIM/999APPLE/IMG_0001.TIF`
(461,064 bytes) and its thumbnail, both owned by 501:501. The TIFF shows the
charging lock screen. Its SHA-256 is
`e2b7b8a6a1e0df17c4a1285460f0fc8421ca771f1fc1d15b2a1c955bcd35e580`.
The automatic PNG conversion retains all 153,600 RGB pixels. The root
Camera Roll directories also retain ownership 501:501; the TIFF destination
on this profile is mobile's home directory.

The complete 512 MiB read-only recovery copy matches the phone's data hash:
`324a907c74745fabdbb5cbce1b8b010263ca2d211912df52b4411e60d0a0f7e3`.
Read-only fsck exits 0 and HFS attributes remain `0x80000100`. The binary
preference remains enabled. N45 root/data, M68 root, both physical and both
logical GPT regions, AHVBOOT and SD boot are unchanged across preparation
and execution. All 14 original M68 HOME files and 13 N45 boot files match.
The phone is left in Jumpdrive with both gadget LUNs read-only and both host
disks unmounted. The exact pre-fix rollback remains on the host; the enabled
preference and saved screenshot remain on M68 data.

Private TIFF/PNG files and reports are under
`work/m68ap-screenshot-20261001-001/post-phone1/`. No Apple binary, plist,
volume or screenshot is committed. This run accepts stock screenshot saving
and recovery extraction; unlocked-home captures, gallery visibility and the
Camera app frame bridge are separate acceptance work.
