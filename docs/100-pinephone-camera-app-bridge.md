# 100. Camera app bridge checkpoint

1 October 2026, AHV-030. The app bridge has a six-request queue, explicit
CoreSurface ownership and asynchronous completion, plus a separately tested
continuous CSI buffer engine. The private compatibility module publishes
`IOCameraSensor` and `AppleH1CamIn` in QEMU and on the phone. The stock app has
now submitted real preview surfaces and received successful frame completion
notifications. **The owner confirms a live image inside stock Camera** in the
sixth trial with the shared-bitmap adapter. The seventh trial's cacheable
capture ring is substantially smoother; the owner confirms upright imagery
and appropriate exposure. Capture completes at 29.507 fps, panel updates at
30.263 fps, and distinct renderer-selected camera images at 7.904 fps.
The 15 fps image target remains open. Still capture and durable photo saving
were unsupported at this preview checkpoint and are subsequently accepted in
[Chapter 101](101-pinephone-camera-still-saving.md). The queue-admission and
renderer-retirement diagnosis is recorded in
[Chapter 102](102-pinephone-camera-render-rate.md).
[Evidence](../validation/pinephone-camera-app-bridge-2026-10-01.json).

## Storage prerequisite

Full userspace attempted to mount its data partition writable. Advertising
the entire medium as read-only caused a mount failure followed by an old-XNU
panic before camera initialization. The optional storage overlay confines
guest data writes to reserved RAM. Root and partition-table writes remain
rejected. Read misses use the physical read path; exhaustion and corruption
fail without a physical-write fallback. Both eMMC write-arming sites remain
disabled when the overlay is configured.

The experiment reserves `0x5a000000..0x5c000000`, outside the actual bootargs
allocator, scanout, graphics and camera allocations. Its 32 MiB holds the
index, two guards and 57,343 dirty sectors. Sync drains accepted RAM writes;
reboot discards them. This preview-test policy does not provide durable photo
storage. Zero overlay fields retain the existing storage policy. Bindings
must be recompiled with the expanded structure.

The completed QEMU run used 81 dirty sectors, retained both guards, reached
`BOOT_TIME` and the original framebuffer client, and completed a requested
BSD/Mach reboot. The backing device was independently opened read-only. Its
1 GiB logical disk hash was identical before and after the run.

## Frame and app ownership

The bridge validates the stock 60-byte preview request and 304 × 400 BGRA
destination (stride 1,216; at least 486,400 bytes), rejecting duplicate or
aliased surfaces. Surfaces, mappings and clients remain retained until
completion or cancellation. Conversion precedes cache publication, descriptor
completion and unlock; notification precedes release. User callback values
remain message cookies, never kernel targets.

The continuous engine uses four disjoint guarded allocations within
`0x59000000..0x59300000`. It distinguishes free, pending, current, ready and
CPU-owned buffers. VSYNC promotes the previously programmed pending address;
only a displaced, completed buffer can become ready. Frame-done is processed
before coalesced VSYNC. A newly programmed address cannot be promoted by the
same observed event. Starvation leaves the current buffer with DMA. The CPU
acquires the latest completed image and explicitly releases it. Hardware
errors stop capture, put the sensor in standby and verify restoration.

The compatibility module creates a native work loop and command gate using
the stock H1 class and user-client ABI, without entering Samsung camera MMIO
startup. The first interface-only checkpoint returned an explicit error.
The subsequent native backend connects the tested power and ring engines:
configuration stores bindings, the first request powers the sensor, and a
serialized timer polls for completed buffers. It discards the initial 700 ms,
converts owned frames into retained app surfaces and releases each input.
Cache maintenance covers one guarded allocation at a time; other buffers may
remain owned by DMA. Closing the client or an idle queue stops capture.

The initial private adapter limited capture to 45 seconds from its first
start. At the owner's request, the next adapter removes that deadline and
the host's scheduled reboot. Capture remains active until client close, three
seconds with no request or completed frame, an error, or requested shutdown.
The requested-reboot adapter joins the command gate and stops capture
before entering BSD shutdown, while the camera work loop remains available.
This also handles a request arriving shortly before the reboot command.
The public builder's `--app-backend` mode emits the original backend API and a configure
entry that does not start hardware; the caller must serialize operations and
stop capture before shutdown. Sensor tables and exact-build app bindings stay
private.

The native candidate also passed QEMU boot, service publication and requested
reboot with an unchanged backing-disk hash. QEMU's established diagnostic
tree disables touch/SPI2. No Camera-app request or LKImageQueue delivery was
observed there; sensor and CSI are not modeled.

## Verification and next trial

The native backend, bitmap adapter and memory guard pass 44 CTests, 466 Python tests and
the repository audit.
Synthetic cases cover surface lifetimes and failure completions, storage
bounds/exhaustion/discard, independent DMA-address latching, held CPU buffers,
starvation, coalesced interrupts, poison guards and error cleanup. These
establish contracts, not physical DMA or app throughput. The backend build
test links all exported entry points with a synthetic sensor plan and rejects
configurations that would share the ring with the diagnostic preview.

Rotated conversion uses an aligned UYVY word read and BGRA word write on
little-endian systems, retaining byte access for unaligned pointers or row
strides. This reduces Device-memory transactions without changing mappings.
The actual 640 × 480 to 304 × 400 dimensions, both rotations, chroma extremes,
odd strides, padding and guards pass an independent color reference and
AddressSanitizer/UndefinedBehaviorSanitizer. The fourth phone trial below
measures native delivery; it does not establish visible display throughput.

No phone was staged or booted for the initial interface-only checkpoint. The
native candidate proceeds through separate physical staging and verification;
app imagery, delivered fps, camera restoration, clean reboot and all eight
physical storage hashes remain acceptance gates until recorded below.
Private Apple artifacts, address bindings, sensor tables, raw decompilation
and captured images remain outside git.

## First physical app-profile boot

The first native app profile booted on the phone, published both camera
services and reached the stock framebuffer client. No touch contact or
capture request arrived during this run, so it did not start the sensor or
establish app preview performance. The requested clean reboot returned to
Jumpdrive; all eight storage hashes matched and both data volumes retained
their clean bits. No data-volume restoration was needed.

The second disposable trial included one bounded Home pulse, an unlock drag
and a Camera-icon tap through the existing test-input globals. It checks
input-module identity and packet acknowledgments, stops if prior physical
touches are observed, and clears injected contacts on shutdown. Input replay
alone is not a Camera-app success result. All replay packets were acknowledged,
but no camera request followed. Shutdown and all eight storage hashes passed.

## First physical app requests

In the third trial the owner unlocked the phone and opened Camera; automatic
input correctly skipped after observing physical touches. MobileSlideShow
submitted six 60-byte requests with the expected 304 × 400 BGRA surfaces.
Sensor startup and surface acquisition succeeded. The first source frame had
CRC `cd2d669d`, luma range 3–255 and mean 98.583; at least eight asynchronous
frame notifications returned success and the app recycled surfaces.

The initial idle calculation counted sensor warmup and conversion against the
time since the last request. It stopped capture as soon as the first queue
drained, before the app returned surfaces. A test harness also interpreted
that restoration as the end of the trial and requested reboot. The owner
reported a black or frozen view. The next adapter counts frame completion as
activity, gives the app three seconds to return buffers, and leaves shutdown
to owner feedback. It also restores the already accepted sensor orientation
table; the first app build had used the earlier 0x41/0x07 defaults.

The third trial stopped active capture through the shutdown gate, restored
sensor power and CSI with intact DMA guards, completed BSD/Mach reboot and
returned to Jumpdrive. All eight hashes and both clean bits matched without
data restoration. These results establish physical request/completion and
cleanup, not visible imagery or sustained 15 fps.

## Continuous delivery with a black app view

The fourth trial removed both timed stops and kept the accepted sensor
orientation. Camera received 279 successful frame deliveries with no bridge
failures. Deliveries 1 through 270 span 300,028,291 ticks of the 24 MHz counter:
269 intervals over 12.5012 seconds, or 21.518 delivered frames/s. This measures
completion throughput, not frames visibly painted by the app. The first
settled source has luma 2–255, mean 101.129, with flip/mirror readback 0x47/0x01.

The owner still saw black. Tapping the shutter closed the iris animation;
the still-image mode returned unsupported, and the idle timeout subsequently
stopped capture. Only after the owner's feedback did the harness request
shutdown. Sensor/CSI/power restoration and DMA guards passed, followed by
clean reboot, all eight matching storage hashes and both clean data bits.

Inspection of the exact local LayerKit framework identifies a likely display
mismatch: Camera inserts CoreSurface objects, while the active CPU bitmap
renderer draws bitmap image objects and skips the surface object type. The
new original `camera_bitmap_queue.c` adapter registers the same locked BGRA
pixels as shared bitmap images, inserts them into the existing queue, and
recycles the source only after the queue's release callback. Six bounded
slots cover the source pool. Synthetic tests cover queue saturation,
collection, invalid geometry, acquisition/registration/insertion failure,
synchronous release and recycling that reenters submission.

The private binding targets only MobileSlideShow's existing queue callback,
using the checked exec/shared-map lifecycle and a guarded in-memory branch.
Its code page is read/execute and its state page read/write. Fixed allocation
refuses occupied addresses; instruction and code readback must match before
execution. Existing native wrapper addresses are preserved, so the new trial
changes only the display extension, script size guard and profile manifest.
The root image and kernel bytes stay unchanged. This adapter remains an
unproven physical candidate until a subsequent trial records visible imagery.


The fifth trial sustained 22.315 native deliveries/s over 61.798 seconds
(1,379 intervals), with the owner again reporting black. The guarded bitmap
installation refused its fixed address because that VM range was occupied,
so no new bitmap callback executed. The refusal left the original Camera
callback intact. Active capture stopped through the shutdown gate, all camera
restoration flags and guards passed, and all eight hashes and both clean
bits matched after reboot. The next private candidate moves its two pages
below the occupied range and uses a checked two-instruction absolute redirect.
Its exact QEMU boot, camera shutdown and reboot gate passes with unchanged
backing storage; physical bitmap display remains unproven.


## First visible stock Camera preview

The sixth trial installed the guarded bitmap callback successfully. The owner
confirmed a moving camera image, reporting that it was very slow. This is the
first confirmed stock Camera preview. Native delivery reached 213 frames with
zero bridge failures; markers 1–210 span 9.092 seconds (22.988 deliveries/s).
Those completions do not measure displayed frames. Orientation, exposure and
sustained displayed 15 fps still need explicit acceptance.

Pressing the shutter selected the unsupported still-capture mode and closed
the iris without saving a photo. No asynchronous photo operation was still
processing. The capture engine idled, then owner feedback triggered a clean
reboot. Sensor/CSI/power restoration and DMA guards passed; the phone returned
to Jumpdrive. All eight storage hashes and both data clean bits match; no restoration was
needed.
The private exact-build binding and firmware artifacts remain outside git.

## Cacheable capture-ring candidate

Complete panel timing groups during the sixth trial measured about 6.071
panel updates/s while native completion ran near 23/s. These are panel
updates, not a count of distinct camera images; elapsed copy time includes
preemption. The result points to competition for the single CPU, without
establishing conversion as the sole cause.

The backend had converted the entire CSI reservation to Device memory after
the original mapper created normal-memory pages. The next private binding
keeps those initial normal pages only for the exclusive capture reservation.
MMIO still uses the existing Device mapping. Before any ring access or DMA,
the original `camera_memory.c` guard checks all 768 small pages, their exact
physical addresses and writable cacheable attributes, the expected MMU mode,
and absence of the early linear alias. Page-table reads stay inside the
reviewed RAM window. It performs no page-table writes or live memory-type
transition. The caller must own the sole allocation and prevent new aliases.

The existing per-buffer ownership protocol cleans and invalidates before
DMA, invalidates after DMA completion, and never cleans stale input over a
new camera frame. Descriptor encodings follow the primary
[Linux ARM hardware definitions](https://github.com/torvalds/linux/blob/master/arch/arm/include/asm/pgtable-2level-hwdef.h);
cache-operation direction is cross-checked against
[Linux ARM DMA cache maintenance](https://github.com/torvalds/linux/blob/master/arch/arm/mm/cache-v7.S)
and the [A53 cache references](../platform/native/pinephone-xnu-a53-cache/README.md).
Synthetic tests reject incomplete or wrong translations, Device/read-only
pages, live aliases, invalid table addresses, read failures and incompatible
MMU settings. The guard also passes ASan/UBSan.

The candidate records 30-frame native phase timings and queue-release
metadata. A queue image counts as selected only when LayerKit reports a
nonzero render-use count; its first-render timestamp supplies the interval.
This diagnoses renderer consumption separately from native completion and
physical panel updates. User-memory diagnostics use the existing checked
copy API on the requesting app thread. The exact emulator and physical
results remain separate; no speed improvement is claimed before measurement.

The exact cacheable-ring candidate passes QEMU boot, service publication and
clean reboot with an unchanged read-only backing disk. The emulator does not
model sensor capture or establish performance; physical results follow below.

## Accepted preview performance, seventh trial

The physical mapping guard passed for all three MiB of the reserved ring.
The owner reports "Significantly better!" and confirms that orientation and
room-light exposure both look right. The source sample spans luma 4–255,
mean 118.024. Native completion delivered 1,561 frames without a bridge
failure; the logged 1,559 intervals span 52.835 seconds (29.507/s).
Complete panel groups report 1,448 update intervals at 30.263/s. The queue
reports 414 distinct images used by the renderer over 52.249 seconds:
413 intervals, 7.904/s. Its 1,591 render uses include repeats of those images.
Panel refresh and native delivery therefore must not be reported as 30 fps
of distinct camera imagery. Incomplete interleaved UART records are excluded.

The stock queue has two entries. It accepted 417 images and dropped 1,138
before the final complete diagnostic record; its release path reported no
error or unknown metadata. Queue capacity and renderer retirement are the
next performance investigation, deferred while the owner prioritizes still
capture and saving. The accepted cached mapping remains in the next profile.

The shutter still requests an unsupported still mode and closes the iris.
After owner feedback, active state was cleanly restored with intact DMA
guards, followed by BSD/Mach reboot and Jumpdrive recovery. All eight storage
hashes and both data clean bits match, without data restoration.
