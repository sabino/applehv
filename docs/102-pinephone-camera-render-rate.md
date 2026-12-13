# 102. Stock Camera image selection throughput

The matched phone comparison raises distinct Camera image selection from
7.893/s with two queue entries to 16.520/s with six. Full-queue drops fall
from about 73% of submissions to zero. Renderer retirement is therefore a
confirmed admission bottleneck. The original ownership helper keeps one of
six capture surfaces available and preserves the completed-update checks.
Native delivery in the faster run is 26.279/s; about 37% of admitted images
are released without selection, so the remaining loss is downstream of
admission. Panel updates remain about 30/s and can repeat a selected image.

AHV-032 follows the accepted preview in
[Chapter 100](100-pinephone-camera-app-bridge.md) and persistent JPEG saving in
[Chapter 101](101-pinephone-camera-still-saving.md).
[The compact evidence record](../validation/pinephone-camera-render-rate-2026-10-01.json)
contains the physical counters, source identity, replay results and limits.
The owner accepts the smoother preview, gallery opening and resumed preview.
New stock JPEGs save and preexisting photo hashes remain intact; complete data copies,
clean reboot, fsck and protected-region checks pass. Saved photos remain VGA
and the owner requests better quality. AHV-032 remains in progress: the
roughly 30/s selection target, interactive slowdowns and image quality still
need work.

## Where the physical frames disappear

The baseline is the retained seventh preview trial, with the cacheable native
capture ring, accepted orientation/exposure and single-core execution.
Complete diagnostic records give:

| Boundary | Measured result | Meaning |
| --- | --- | --- |
| Native delivery | 29.507 frames/s | 1,559 intervals across 52.835 seconds |
| Queue admission | 417 accepted, 1,138 dropped | 73.18% of 1,555 submissions are dropped |
| Renderer selection | 414 distinct images, 7.904/s | Mean interval between distinct selections is 126.51 ms |
| Renderer use | 1,591 uses of those images | Mean 3.843 uses per distinct image |
| Panel update | 30.263 updates/s | Updates can repeat an already selected image |
| Release accounting | 415 releases, one not rendered | Zero unknown metadata and zero recorded error |

The queue counters account for the large loss after native delivery. They
do not separately count the no-free-entry branch; the next diagnostic must
distinguish it from every other admission failure. The selected-image
counter also does not prove that each selection reached physical scanout.
Panel updates must not be reported as 30 distinct camera images/s.

```mermaid
flowchart LR
    A["Native delivery: 29.5 frames/s"] --> B["Camera queue: 2 entries"]
    B --> C["73.18% admission drops"]
    B --> D["Distinct selection: 7.9 images/s"]
    D --> E["Repeated rendering: 30.3 panel updates/s"]
```

Native phase measurements average 0.415 ms polling and 10.658 ms delivery
per acquired frame. Delivery includes conversion, cache completion and
notification. The previously measured panel-copy wall time is about 18 ms.
These timings include preemption and are not isolated CPU costs. They do not
rule out an additional scheduling or pixel-copy limit once admission improves.

## The queue and renderer contract

Private inspection uses the exact M68 LayerKit binary, SHA-256
`7d449bd9b24e960541f6b23638039b08bd3d44231795b91970527dde73010bdf`.
Its identity is checked against the original root artifact. Apple code and
generated bindings remain in ignored private work.

1. `CameraImageQueueHelperCreate` creates a queue with capacity two. The
   native bitmap adapter has six slots; its pool does not enlarge this queue.
2. Admission calls `LKImageQueueCollect` to obtain a reusable entry. The
   bitmap adapter drops the incoming image if none is available.
3. `LKShmemImageQueueCopyImageInfo` selects an image using the render
   timestamp. A previously selected image remains protected while the
   completed update is earlier than its last use.
4. Each repeated render refreshes that image's last-use update. A render
   call therefore does not imply that another queue entry can be recycled.
5. The default display has three framebuffer pages; the physical trace
   confirms a cycle of three surfaces. `LKDisplayFinish` returns completion
   associated with the page being reused, after its swap wait.
6. `LKRenderUpdateBegin` receives that completed update separately from the
   current update. Recycling an image must retain this completion check.

The queue can consequently fill while the renderer continues displaying the
same image. The sensor can keep delivering frames; those frames are dropped
at admission until an entry becomes reusable. This explains why a working
30 Hz camera and panel do not establish 30 distinct rendered images/s.

Insertion uses current Mach time converted by LayerKit. Selection uses the
display-link timestamp converted by LayerKit. An older render timestamp can
delay selection of a newly inserted image and extend occupancy. The native
software tick reads actual uptime and derives the elapsed interval from the
previous tick; it does not accumulate an assumed fixed 16.667 ms step.
The physical run has no per-frame timestamp-age or completed-update trace,
so its actual delay remains unmeasured.

## Replay of the stock ARM bookkeeping

The isolated CPU experiment executes unchanged queue creation, insertion,
collection, image selection/release, render-update creation and display
page-completion functions. It supplies synthetic bitmap IDs and stubs service
boundaries: allocation, locks/atomics, thread-local callback state, Mach time
conversion, shared-memory allocation and framebuffer swap. It does not
execute sensor capture, pixel rendering, the kernel or physical display.

Each of twelve scenarios submits 400 frames at the measured 29.507 Hz and
renders at the measured 30.263 Hz with an initial 1 ms phase offset. Only
queue capacity, display page count and render-timestamp age vary. All pass
without invalid memory access; the source binary remains unchanged.

| Queue entries | Display pages | Render timestamp age | Accepted / dropped | Distinct images/s |
| --- | --- | --- | --- | --- |
| 2 | 3 | 0 ms | 135 / 265 | 9.915 |
| 2 | 3 | 16.667 ms | 120 / 280 | 8.827 |
| 2 | 3 | 33.333 ms | 103 / 297 | 7.584 |
| 6 | 3 | 0–33.333 ms, three scenarios | 400 / 0 each | 29.452–29.524 |
| 2 | 1 | 0 ms | 400 / 0 | 29.452 |
| 2 | 1 | 16.667 ms | 300 / 100 | 22.124 |
| 2 | 1 | 33.333 ms | 201 / 199 | 14.763 |
| 4 | 3 | 0 ms | 400 / 0 | 29.452 |
| 4 | 3 | 16.667 ms | 350 / 50 | 25.824 |
| 4 | 3 | 33.333 ms | 303 / 97 | 22.292 |

The one-page control sustains the input rate with two entries and zero
timestamp age. The three-page cases lose frames with the same input and
render clocks. Six entries sustain the input across every tested age while
keeping the original retirement checks. This reproduces the proposed
admission bottleneck without imposing an 8 Hz timer.

These are bookkeeping results, not CPU-speed benchmarks or predicted phone
frame rates. The replay does not establish a 33.333 ms delay on the phone.
Additional registration, rendering and memory traffic may become limiting
when more images are admitted.

## Next controlled comparison

The comparison described below has now run. Its results are recorded in the
final section; the remaining investigation measures renderer timing and
pixel-processing cost.

Compare the current capacity two with capacity six, matching the existing
six native bitmap slots. Preserve the stock completion checks and pixel
ownership. Measure no-free-entry drops separately, insertion and first
selection times, current/completed update IDs, last use and release times,
and distinct selection rate independently of panel update rate.

Keep sensor geometry, exposure and single-core operation unchanged. Before
physical execution, require the exact-build guards, ownership tests, QEMU
boot/reboot and a verified rollback bundle. After owner feedback and clean
shutdown, verify the saved JPEG hashes, complete clean data readback, fsck
and all nine protected regions. The accepted saving profile and its two
persisted photos remain the baseline.

## Implementation and producer reserve

The original bitmap ownership helper now accepts a configured maximum number
of images in flight. Zero retains the existing six-slot behavior; the Camera
binding uses five. Collection still executes first, so completed images can
return ownership before the admission decision. Images already queued or
being released count toward the limit. A budget drop recycles the incoming
surface without retaining, locking or registering it.

Exact stock inspection confirms that Camera allocates six preview surfaces.
Retaining all six would leave no future capture callback to drive collection.
The final helper therefore keeps one producer surface available. Its host
tests cover that reserve, out-of-order completion, stale callbacks after slot
reuse and reentrant recycling while every other slot is occupied. ASan/UBSan,
45 CTests, 466 Python tests and repository audit pass.

An additional isolated CPU probe executes the generated helper together with
the unchanged stock ARM queue and display-completion functions. With six
capture surfaces, capacity six admits all 400 frames and selects about
29.5/s for the tested 0, 16.667 and 33.333 ms timestamp ages; at most five
surfaces are retained. At 100 ms age, the reserve causes bounded drops and
maintains about 20 distinct images/s with no producer starvation. The earlier
unreserved control retains all six surfaces and stops delivering callbacks.
Missing-lock and failed-registration controls recycle every submission and
leave no held pixels or registered buffers. Flush followed by completed
display updates and collection returns every accepted surface.

The matched baseline keeps capacity two; the performance candidate changes
only the guarded capacity argument to six. Both use the same ownership helper
and diagnostic counters, reporting no-free-entry drops separately from other
failures and sampling insertion, first selection, last use and release time.
The 64-byte telemetry ABI and the accepted still/JPEG path remain intact.
An isolated stock-encoder regression decodes the same valid 640×480
synthetic-input JPEG from the generated helper, with bounded missing-surface
and failed-lock controls. This CPU check does not establish physical saving.

The exact baseline and candidate pass QEMU clean reboot in 117.18 and 100.21
seconds. Their disposable disks change 29 and 27 sectors, respectively, all
inside M68 data; both copies are clean, pass fsck 0 and preserve the immutable
source backing. The final phone comparison follows these gates.

## Matched physical comparison and remaining limit

Both profiles retain the same sensor geometry, exposure, single core,
five-image ownership budget and still/JPEG path. The guarded queue-capacity
argument changes from two to six. Counters are sampled before the first
still request, avoiding the encoder pause in the comparison.

| Measurement | Two entries, run 13 | Six entries, early steady run 14 |
| --- | --- | --- |
| Native delivery | 29.621/s | 26.279/s |
| Distinct image selection | 7.893/s | 16.520/s |
| Recent approximately 20-second selection window | 7.994/s | 16.449/s |
| Accepted / dropped | 310 / 855 | 2,593 / 14 |
| Full-queue drops | 856 | 0 |
| Released without rendering | 1 | 955 |
| Unknown metadata / errors | 0 / 0 | 0 / 0 |

Baseline counters are separate concurrent reads: its 856 full-queue events
and 855 total drops differ by one sampled event. This is not a negative
failure count. The candidate's admission drops are ownership-budget or
other failures, under 1% of submissions. Approximately 37% of its admitted
images are never selected. Enlarging the queue removes the measured
admission limit but does not make the renderer follow every native frame.

The longer pre-still candidate interval averages 16.496 distinct images/s
across about 228 seconds. Its final 17.85-second window falls to 12.662/s
during owner interaction, including screenshots and Camera actions; it must
not be described as uniformly sustaining at least 15/s through those actions.
The counters measure image selection, not independent physical scanout.

Run 13 saves two additional valid JPEGs; run 14 saves another. All five
640×480 JPEGs decode with EXIF orientation 6 and valid 75×75 thumbnails.
Each full 512 MiB post-run data copy matches the phone, is clean and passes
fsck 0. All nine protected regions remain unchanged in each interval.
All preexisting JPEGs remain byte-identical, including the two original
accepted photos. The subsequent diagnostic run retains the run-14 photo
as its persistence baseline. No legitimate photo is restored or discarded.

Recovered screenshots and saved photos show real, upright sensor content.
The photos are small and soft; single screenshots do not classify the
owner's moving-line report. Higher-resolution sensor capture and a
controlled mains-frequency test remain separate from the accepted queue
comparison.


## Lifetime and CPU readout

A subsequent run adds a coherent, read-only image-lifetime snapshot copied
from the app into kernel diagnostics. Ownership and capture remain unchanged.
The owner reports stable preview. Its recent 19.75-second preview window
selects 15.751 distinct images/s with zero full-queue drops. A photo/gallery
gap and two preview sessions make the whole-run rate unsuitable for a
steady-preview claim.

Of 62 complete, valid sampled lifetime records, 34 images are rendered and
28 are released without rendering. Rendered images wait 17.05–57.66 ms from
insertion to first selection, median 32.86 ms and mean 31.80 ms. Sampled total
lifetimes range from 14.48 to 231.36 ms. Interleaved UART output omits some
incomplete records; these samples are not a complete per-frame census. The
reported maximum last-use ID is not a completed-safe update ID.

Read-only hardware registers confirm the CPU actually selects its locked
816 MHz PLL (`PLL=90001031`, mux/AXI register `00020102`, AXI divide by three).
DCDC2 reads `b6`, whose voltage code 54 decodes to 1.040 V, with the rail
enabled. No clock or CPU-rail write is performed. Register interpretation
uses the [Linux A64 clock driver](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/clk/sunxi-ng/ccu-sun50i-a64.c),
[AXP803 register definitions](https://raw.githubusercontent.com/torvalds/linux/v6.12/include/linux/mfd/axp20x.h)
and [regulator voltage ranges](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/regulator/axp20x-regulator.c).
The exclusive camera ring passes its complete Normal WB page-table guard.

The diagnostic run saves a sixth valid stock VGA JPEG and preserves all five
previous JPEG hashes, including the preceding candidate's new photo. Clean
reboot, complete 512 MiB matching data copy, fsck 0 and all nine protected
regions pass again. Better detail in saved photos remains required.

## Final charging and diagnostic-cadence trial

The owner requests a final trial and then use of the phone's laptop USB port.
The accepted source is reproduced byte-for-byte before changing the display
copy report from every four frames to every 64. Exactly two immediate bytes
change, with every native symbol address unchanged. Scanout, image selection,
queue ownership and retirement checks remain intact. The accompanying
[reversible USB input trial](86-pinephone-native-battery-and-power.md)
uses the independently reviewed 900 mA budget for this laptop connection.
Non-pixel functions use size optimization to keep the native Camera module
at 31,896 bytes within its fixed 32 KiB slot; pixel converter flags stay
unchanged.

Before the first still, the approximately 57-second physical interval delivers
27.131 native frames/s and selects **17.785 distinct images/s**; its recent
19.58-second window selects 17.821/s. There are zero full-queue drops, nine
other drops, zero unknown metadata and zero error. About 34% of released
images remain unrendered. This trial changes charging, diagnostic cadence and
non-pixel compiler optimization together, so it does not isolate their
individual performance effects or prove the 30/s target. A photo/gallery
pause is excluded; the initially retained prefix failed to exclude that pause
because the first request's UART prefix interleaved. The corrected analysis
uses the intact request payload.

The comparable recent diagnostic window carries about 971 UART bytes/s,
against about 1,967 bytes/s in the preceding trace profile. At 115,200 baud
with 8N1 framing, their minimum wire occupancy is 8.43% and 17.08% of wall
time. These are wire estimates, not proof of blocking CPU time. The actual
CPU still selects 816 MHz and DCDC2 still reads 1.040 V, with no clock or CPU
rail write. Eleven steady Camera samples all charge the battery, with a
101 mA median net current at the verified 900 mA input limit.

The owner confirms stable preview, photo opening and resumed preview. The
new seventh JPEG is valid 640×480 with portrait EXIF orientation and a valid
thumbnail; all six preceding JPEGs remain byte-identical. Native source
restoration, USB-limit restoration, clean reboot, complete matching 512 MiB
data copy, fsck 0 and all nine protected regions pass. The source suite passes
46 C tests and 466 Python tests, and the repository audit passes. The phone
ends in recovery with the original USB limit and host mounts released.

At the owner's request, higher-resolution photos and the remaining throughput
work are deferred to the next session. AHV-032 stays in progress. The next
photo experiment should keep the accepted VGA preview, capture additional
real sensor detail for the stock 1600×1200 photo geometry, review its separate
memory/DMA reservation and cached mappings, then prove saved-photo quality,
preview restoration, persistence and protected storage. The moving-line
report and startup responsiveness also remain open; neither is claimed fixed
by this trial.
