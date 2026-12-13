# 89. Native screenshot shortcut and host extraction

**Current result:** Volume Down saves a stock screenshot; six captures were
recovered and verified across trials 16 and 18. They are saved on the phone,
but **will not appear in the N45 Photos gallery**. This iPod profile excludes
Camera Roll when camera capability is absent. Its visible synced Photo Library
is a separate database, and automatic extraction does not add captures to it.
To inspect them now, use the extracted PNG/TIFF files on the host.

The original 4A102 SpringBoard reads `SBMobileScreenshotr` from its preferences.
Its `ringerChanged:` handler at `0x0000ba14` captures a screen image only when
Home is held and that preference is true. It writes `IMG_####.TIF` and a
thumbnail beneath the process home directory's `Media/DCIM/999APPLE`.
Ghidra also confirms the HID filter: Home is page 0x0c/usage 0x40; the ringer
switch is page 0x0b/usage 0x2e. No executable or capability change enables it.

The native mapping is Power → Power, Volume Up → Home, Volume Down →
screenshot. The last action schedules Home down, ringer down, Home release
and ringer restoration at five-poll intervals (nominally 200 ms). Repeated
requests during capture coalesce. A held physical Home stays held; restoration
waits until it is released, avoiding another capture. Failed dispatch keeps
the same edge pending for retry. Power and the existing PEK acknowledgement
path remain unchanged. No PMIC configuration or CPU clock write is added.

`seed_pinephone_screenshot_preference.py` changes only the stock boolean
preference in an isolated data copy, retains the exact prior plist, preserves
binary/XML format and other settings, verifies readback and checks fsck.
Optional `--prepare-camera-roll` creates missing root/mobile Camera Roll
directories with ownership 501:501 while preserving existing directories.
The shortcut assumes the
initial released ringer state supplied by the original HID service.

`extract_pinephone_screenshots.py` reads an immutable 512 MiB post-run image.
It checks both mobile and root screenshot directories, accepts only stock
regular-file TIFF names, preserves each TIFF and creates a PNG with the same
pixels. It refuses an existing output and verifies the image hash is unchanged.
The physical post-run copy helper invokes it automatically after full copy,
hash, clean-bit and fsck checks. Images stay in ignored host work storage.
Pillow is optional and required for PNG conversion.

Host controls check button mapping, chord order, coalescing, failed-event retry,
held-Home restoration and TIFF pixel preservation. All 30 CTests and 447 Python
tests pass. The screenshot candidate fit the reserved input space
(26,968 of 27,648 bytes); the accepted finger-identity revision is
27,272 of 27,648 bytes. The first two QEMU chords preceded the original HID client attachment and
therefore did not test the consumer. A later run waited for that attachment,
reached the pinned original `ringerChanged:` handler with the preference
true and Home held, and saved a 320×480 TIFF. It then completed a clean
reboot. The public extraction helper preserved the TIFF and converted it
to PNG; logs are in `work/native-brightness-20260930-001/qemu9-screenshot/`.

Physical trial 16 confirmed the screen flash and saved four stock TIFFs
in `mobile/Media/DCIM/999APPLE`. Three show the offline grid; the fourth
shows Home. All four converted to 320×480 PNGs. A full read-only 512 MiB
post-run copy matched the UART SHA-256, retained the clean data bit, passed
fsck and confirmed the unchanged root hash. The data SHA-256 is
`6654578efe169c4ac1b38ac3afeca8c232ce85d07273cc53c48805f56c849c0a`.
Images and the extraction report are under
`work/native-touch-gate0-20260929-001/post-brightness-photo-screenshot-run16/screenshots/`.

The N45 Photos app excludes the Camera Roll when camera capability is
absent, as verified in chapter 87. The saved screenshots are valid even
though they do not appear in that app's synced Photo Library. This feature
provides automatic host extraction; it does not import screenshots into
the synced database.

Trial 18 added two captures, giving six valid stock images in the post-run
copy. Extraction, clean-bit, full data hash, fsck and unchanged-root checks
all passed. Its data SHA-256 is
`da79d8ea036df8039e45c28400d5cf82dc3c77de1ac19fbff1f857aac0b85ff7`.

## Spinlock regression trial, 30 September 2026

Trial 19 retains the screenshot chord in the 27,328-byte input module and
saves `IMG_0007.TIF`, a valid 320×480 Notes frame, after native spinlock
installation. The full recovery copy passes hashes, clean-bit and fsck
checks with unchanged root; automatic extraction now yields seven TIFF/PNG
pairs. The N45 Camera Roll visibility limit remains. Evidence is under
`work/spinlock-atomic-20260930-001/post-spinlock-run19/screenshots/`;
see [spinlock validation](90-pinephone-spinlock-speed.md).


## M68 stock preference fix, 1 October 2026

The existing shortcut also saves a stock 320×480 TIFF on the separate M68
HOME profile after enabling `SBMobileScreenshotr` in `com.apple.springboard`
and preparing its missing Camera Roll directories. One physical boot saves
a charging lock-screen TIFF under mobile's `999APPLE`; automatic PNG
extraction matches every pixel. The user reports a temporary pause after
pressing the key. Clean reboot, data fsck and all protected-region hashes
pass. This fix changes no button code and does not establish M68 gallery
visibility. [Exact reader, preparation and evidence](97-m68ap-screenshot-preference.md).
