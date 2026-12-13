# 101. Stock Camera still capture and durable saving

AHV-031 is accepted. The single-core stock Camera now saves genuine 640×480
sensor JPEGs and thumbnails through PhotoLibrary. Two captures resume preview;
the owner accepts gallery display and reopening both photos after a fresh boot.
Both JPEGs survive that reboot byte-for-byte. Complete 512 MiB data readbacks
are clean, pass read-only fsck and preserve all nine protected regions.
The owner requested this work after accepting the preview and committing its
changes. Distinct preview rendering remains about 7.9 images/s, as recorded
in [Chapter 100](100-pinephone-camera-app-bridge.md); AHV-032 investigates that
gap from the roughly 30 native deliveries/s in
[Chapter 102](102-pinephone-camera-render-rate.md).

## Capture and stock encoding contract

The original `camera_still.c` converts a CPU-owned 640×480 UYVY sensor frame
to packed YUYV without upscaling. It preserves the pair's chroma while
supporting zero or two quarter-turns. The private integration composes the
accepted preview rotation with the stock portrait EXIF transform. The source
and destination must have bounded, separate extents; invalid dimensions,
overlaps and unsupported rotations fail before writing pixels.

The original bridge accepts the existing preview request or a full-frame
still request with flags zero. It retains and maps the actual destination,
finishes ownership and cache synchronization before asynchronous completion,
and releases it afterward. A client-scoped abort returns each pending
preview request exactly once so the stock shutter state machine can drain
its queue. The native sensor remains available for the following still.

A separate synchronous operation converts only the completed YUYV still
to the stock 400×300 BGRA thumbnail. It rejects callbacks, compositor options,
pending capture surfaces and aliased buffers. Partial acquisition and failed
conversion release all acquired resources. Other accelerator operations
remain unsupported.

The private exact-build integration supplies the sensor's real VGA geometry
to Camera's existing allocation and capture code. The latest candidate uses
ten checked words across three private COW pages to install the geometry,
existing bitmap adapter and direct JPEG-entry redirect in one
suspended-task transaction. Broader byte guards, readback, original protection
restoration and rollback use the already tested transaction implementation.
Apple bytes, exact bindings and generated firmware remain in ignored work
copies. The root image and kernel are unchanged.

The stock Camera framework has an existing software JPEG fallback for packed
YUYV. The first phone trial instead opened the obsolete Samsung hardware JPEG
client. That accelerator cannot encode on the PinePhone. The revised private
integration checks the exact JPEG class constructor and virtual method slot,
then installs an original client-open method that returns unsupported. It
clears the output client pointer, preserves the generic IOService methods and
covers later instances of the same JPEG class. The physical trial confirms
that Camera selects its software fallback. Its PhotoLibrary path supplies
metadata, album registration and disk storage. The saved JPEG is encoded
by the stock implementation from the actual sensor surface.

The software path reads surface width and height before its first buffer lock.
The exact CoreSurface allocation code initializes only the client reference
and surface ID; its lock fills the remaining descriptor fields. The first
metadata candidate handled the image-queue callback's event 16, but
PhotoLibrary consumes that event itself and forwards only preview event 8 to
the helper. The latest candidate redirects the exact JPEG function entry,
locks and validates its supplied still surface, unlocks it, then executes the
two displaced prologue instructions and continues in the unchanged stock
encoder. Missing, un-lockable or mismatched surfaces clear the output and
return failure before the stock encoder. A task-matched, read-only kernel
diagnostic also records the descriptor observed when the JPEG client opens.

## Storage and acceptance

The candidate turns off the disposable RAM overlay in the existing bounded
storage adapter. A native rebuild proves that only its two optional overlay
configuration fields change; all storage symbols and the root-read-only
policy remain identical. Writes are confined to M68 data sectors
4743168–5791743. The complete clean pre-trial data image is retained as a
rollback. N45 volumes and default boot files, M68 root, GPT, SD boot and
the M68 HOME rollback stay protected.

The emulator must boot and cleanly reboot on a disposable disk clone, with
all changed sectors inside M68 data, a clean filesystem check and an unchanged
source disk. It does not model the sensor or establish photo capture. The
physical acceptance requires an actual shutter operation, resumed preview,
a valid JPEG and thumbnail, gallery visibility, and the same photo surviving
a fresh boot. Recovery requires a full hash-verified data copy, read-only fsck
and matching hashes for every protected region outside the writable data.
Each physical trial remains running until owner feedback.

## Host validation

The full suite passes 45 CTests and 466 Python tests. Synthetic still tests
cover byte order, chroma, rotation, reduction, color conversion, padding,
invalid extents, aliasing, ownership cleanup, completion cookies, cancellation
and partial failures. The still tests also pass ASan/UBSan. The native camera
module is 32,424 bytes and fits its existing 32 KiB reservation. The updated
EL0 helper is 2,592 bytes within its existing code page. The generic checked
transaction now permits twelve words; its new host test installs all twelve
across three pages and injects every one-shot callback failure. These results
prove host contracts and cross-building. Physical saving is established by
the separate capture and persistence trials below.


## Emulator gate

The first writable-candidate run exited before its requested reboot, without
an observed panic. Its cause remains unclassified; it is retained as a failed
gate. Two subsequent runs of the identical candidate pass service publication,
camera shutdown and requested Mach reboot in 100.16 and 100.57 seconds overall.
Each changes 29 sectors, all within the allowed M68 data region. Both data
copies have the clean bit set and pass read-only fsck with exit 0; the source
disk remains unchanged. No sensor or still request executes in this emulator.
[Compact evidence](../validation/pinephone-camera-still-saving-2026-10-01.json).

## First phone still and recovery

The first physical trial installs all eight guarded geometry/bitmap words,
drains preview requests, acquires the actual 640×480 packed YUYV surface and
completes the still with error zero. The owner reports that the shutter stays
closed. The trace then opens the Samsung hardware JPEG client; no thumbnail
transfer or resumed preview follows, and the full data copy contains no saved
JPEG. Native camera shutdown restores CSI and sensor state, but the guest does
not reach the Mach reboot marker before recovery.

The complete 512 MiB data copy matches the phone and passes read-only fsck,
but its clean bit is unset. All nine protected regions outside M68 data remain
unchanged. Recovery restores the retained clean pre-trial image using three
individually checked 16 MiB chunks, verifies the full data hash and every
protected region, and leaves the boot profile unchanged. The unsuccessful
trial image is retained for diagnosis. No saved photo is discarded.

The revised JPEG-client guard installs successfully in the emulator. Its exact
candidate passes service publication, native camera shutdown and requested
Mach reboot in 104.3 seconds overall. All 29 changed sectors lie
inside M68 data; the copied filesystem is clean, read-only fsck returns zero
and the immutable source matches. This verifies the class guard and boot
regression path, not an encoded photograph.

## Software JPEG trial and metadata reproduction

The second phone trial completes the real still with error zero and rejects
the unsupported hardware JPEG client. The owner reports that Camera exits
after the shutter operation. No thumbnail transfer or saved JPEG follows;
there is no available app crash report to establish its exact exit cause.
Native restoration and requested Mach reboot pass. The full 512 MiB data copy
matches the phone, has its clean bit set and passes read-only fsck with exit 0.
All nine protected regions match. Its clean data image becomes the next
rollback baseline without restoring or discarding data.

A private ARM CPU experiment executes the stock JPEG implementation against an
original synthetic YUYV gradient. With dimensions available, it produces a
valid 640×480 JPEG. With a newly allocated descriptor modeled as zero until
the first lock, the same encoder reaches its fatal empty-image error before
locking. Executing the compiled photo-event helper first balances one lock
and unlock, and the unchanged encoder then produces a valid 27,991-byte JPEG.
Missing-surface and failed-lock controls also pass. These experiments stub
allocation, CoreSurface and CFData services; they do not reproduce the phone's
actual pre-lock descriptor contents or establish the physical crash cause.

The exact metadata-preparation candidate passes emulator boot, camera shutdown
and requested Mach reboot in 104.83 seconds. Its 29 changed sectors are all
inside M68 data; the filesystem is clean, fsck returns zero and the source disk
is unchanged. Physical capture and persistence remain the acceptance gates.

## Photo-event miss and direct JPEG entry

The third phone trial confirms that the photo-event helper does not execute:
the still again completes with error zero, software JPEG is selected and
Camera exits before thumbnail transfer. The read-only JPEG diagnostic sees
an unprepared descriptor, while the trace contains no metadata-helper marker.
Reviewing the app callback proves that PhotoLibrary handles event 16 directly
and invokes the image-queue helper only for preview event 8. The full data copy
matches the phone, has its clean bit set and passes read-only fsck with exit 0;
all nine protected regions match and no JPEG was saved.

The directly redirected JPEG entry passes the private ARM CPU experiment using
the actual generated helper and the original stock encoder. Starting with zero
modeled metadata, the helper locks and validates the 640×480 packed YUYV
surface, executes the displaced prologue and unchanged software encoder, and
produces a valid 27,991-byte JPEG. Missing-surface and failed-lock cases return
zero, clear the output pointer and allocate nothing. These services remain
host stubs rather than the physical CoreSurface implementation.

The exact direct-entry candidate passes emulator boot and requested clean
reboot in 101.3 seconds. All 29 changed sectors remain inside M68 data, fsck
returns zero, the clean bit is set and the immutable source disk matches.
That gate precedes the physical capture and persistence tests below.

## Accepted JPEGs, gallery and fresh-boot persistence

The fourth capture trial installs the ten checked words and completes two
real still requests with error zero. At software-JPEG entry the read-only
diagnostic observes initialized 640×480 descriptors, packed 1,280-byte rows,
nonzero bases and readable first/last sensor pixels. Both stock JPEG encodes
reach the synchronous thumbnail operation, which completes with error zero.
Preview deliveries continue after each capture. The owner reports the second
photo visible, with the first initially displaying black despite its thumbnail.

After owner feedback, native shutdown and Mach reboot complete without a panic.
The full 512 MiB data copy matches the phone, has the clean bit set and passes
read-only fsck with exit 0. All nine protected regions match. The retained data
SHA-256 is `d346182b8bfda56021107a424435d9e663f3b503d83d782bee84ed0e1be22fea`.

Two JPEGs and two 75×75 JPEG thumbnails are extracted from the stock album:

| File | JPEG bytes | Encoded pixels | EXIF orientation | Displayed pixels |
| --- | ---: | --- | ---: | --- |
| IMG_0001.JPG | 33,327 | 640×480 | 6 | 480×640 |
| IMG_0002.JPG | 33,397 | 640×480 | 6 | 480×640 |

Both files fully decode on the host with nonconstant color channels and show
the upright photographed scene. The first JPEG itself is not black. Its first
on-phone black view remains an unclassified transient display issue.

An unchanged-candidate fresh boot starts from that exact clean post-capture
baseline. The owner confirms that both saved photos reopen, including the
first. No new still request executes. After feedback the guest again shuts down
and reaches Mach reboot without a panic. A second complete readback matches
the phone, remains clean and passes fsck 0; all nine protected regions match.
Its data SHA-256 is
`dc142079bee6056427af26a92ed5edfc492110c638c1151ae0da51af4902130b`.
The two JPEG hashes are unchanged across the fresh boot:

| File | SHA-256 before and after reboot |
| --- | --- |
| IMG_0001.JPG | `caa09e2b70c1f9b989f08e4224a383473bba124dc17370c70388c2e423c1aa79` |
| IMG_0002.JPG | `3d05f47667aa4df22eeb42211d196a6fdf795812bde736117b85452ea5e21a01` |

Both clean images and the saved photos are retained. Higher-resolution sensor
modes are untested; this acceptance uses genuine VGA pixels without upscaling.
The next explicit issue diagnoses queue admission and retirement behind the
roughly 8 distinct preview images/s. No performance behavior changes in this
saving checkpoint.
