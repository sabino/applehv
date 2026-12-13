# 87. Offline Photos and pinch fixture

**Current result:** the synced Offline Grid album is visible in N45 Photos,
and trial 18 received user confirmation of pinch enlargement. Network is not
required. The original Camera Roll attempt described first below was hidden
by N45's camera-capability gate; it was superseded by the synced fixture.
Screenshots saved under DCIM are also hidden from the gallery; automatic host
extraction is described in [chapter 89](89-pinephone-screenshots.md).

The fixture uses original grid artwork. No Apple artwork, executable or device
capability is added or changed.

## Earlier directory-backed Camera Roll attempt

The local N45AP `PhotoLibrary` CameraAlbum initializer calls
`MLPhotoDCIMDirectory initWithDCIMPath:` with the mobile media directory plus
`DCIM`. The original `MusicLibrary` directory reader enumerates eight-character
DCF directory names, then groups files by their four-digit image number.
`MLPhotoDCFFileGroup` defaults to `JPG`; its validity check requires that main
extension. The verified path methods append `THM` for thumbnails and `LRZ`
for low-resolution previews. These paths were checked in Ghidra and their
PC-relative selector/CFString references resolved from the private binaries.
This is a directory-backed Camera Roll; it needs no invented SQLite schema.

`python3 -m scripts.seed_pinephone_camera_roll --data-copy ... --out ...`
creates isolated before/after copies of a 512 MiB regular-file data image.
It refuses an existing output or an existing DCIM tree, creates an original
baseline JPEG and two previews, imports only `mobile/Media/DCIM/100APPLE/`
with mobile ownership (501:501), checks every file's readback, and runs
read-only fsck before and after. The source image is untouched. The fixture
generator needs Pillow 10.1 or later; it is optional to the core scaffold.

| File | Pixels | Purpose |
| --- | --- | --- |
| `IMG_0001.JPG` | 1200 × 1600 | Full-resolution numbered grid for pinch/drag |
| `IMG_0001.THM` | 120 × 160 | Album thumbnail |
| `IMG_0001.LRZ` | 240 × 320 | Initial low-resolution preview |

The grid's central label and fine lines make scale changes visible. All three
files are baseline RGB JPEGs with EXIF orientation 1. Synthetic tests check
dimensions, JPEG format, nonprogressive encoding, archive path scope and
mobile ownership; the archive writer refuses overwriting an existing file.

The initial proposed acceptance was to open Photos, select Camera Roll and the grid, spread and
pinch two fingers, then drag the zoomed image. Record simultaneous contact IDs
and the user's visual result. A clean UART reboot, full post-run data copy,
fsck exit 0, unchanged root hash and exact data rollback complete the gate.
The fixture does not itself establish that two-finger zoom works.

The fixture was staged on the private data volume with exact changed-sector
backups in `rollback-offline-photo-20260930` on AHVBOOT. Kernel/input boot
files were unchanged for the first trial. That trial exposed the allocated
Z2 descriptor regression described in [touch gate 0](85-pinephone-touch-gate0.md).
The corrected trial accepted touch and the user confirmed unlock. Settings
counted one photo, but Photos showed no album. Ghidra inspection of the
original `PLPhotoLibrary albums` at `0x32d44a40` confirms that the Camera
Album is added only when `GSSystemGetCapability(kGSCameraCapability)` is true.
The read-only N45AP capability plist has no camera capability. Synced albums
from `MLPhotoLibrary` remain an available album source. The DCIM reader is
valid, but its album is excluded on this device profile.

That failure led to the synced Photo Library below. Root files and device
capabilities remained unchanged. The original Camera Roll fixture and exact
sector backup are retained as a diagnostic.

## Synced N45 fixture

The original `PLPhotoLibrary photosDirectory` calls `UIMediaFilesDirectory`
and appends `Photos`. `MLPhotoLibrary _loadImageLibrary` appends
`Photo Database` and passes it to the original image database reader.
The local format table includes IDs 3004, 3011, 3008 and 3009. This is the
album source that remains visible on N45 without a camera capability.

The external [libgpod source](https://github.com/gtkpod/libgpod) at commit
`7982c5554f78dde47fd006afbeff659201d6db3d` generated one original grid photo
and two albums (Photo Library and Offline Grid). Its N45 formats produce
`F3004_1.ithmb` (8,192 bytes), `F3011_1.ithmb` (12,640 bytes),
`F3009_1.ithmb` (38,400 bytes), and `F3008_1.ithmb` (614,400 bytes).
The library parsed the result back as one photo and two albums.
It was built only in ignored work storage; no system install was performed.
Local build adjustments disabled optional documentation/translation tooling,
selected the installed libplist package name and allowed legacy deprecations.
No external library source is copied into the scaffold.

`seed_pinephone_synced_photos.py` imports only those four thumbnail files
and the database into `mobile/Media/Photos`. It refuses an existing library,
extra paths, symlinks and wrong thumbnail lengths, preserves the source image,
verifies imported bytes and runs fsck before and after. The isolated image
also contains the screenshot preference described in chapter 89. Exact
changed-sector backups protect staging; no root file or capability is edited.
Physical trial 16 showed the grid in Photos, as confirmed by the user and
three original screen captures. The user reported that pinch did not zoom.
The bridge logged simultaneous active contacts, but that is not proof that
the original gesture consumer received two valid fingers. Visible pinch
acceptance was unresolved until the finger-identity fix in trial 18.

Trial 18, with the distinct finger identities described in chapter 85,
received user confirmation that pinch enlarged the visible grid. The synced
fixture is now accepted as offline zoomable content on the physical phone.
