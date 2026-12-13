# 95. M68AP 4A102 Camera interface map

1 October 2026. Read-only Ghidra inspection of the exact stock M68AP root
(`14fbd2206049e6d48a17791a92c1ddda0ff82a71638f0b9bfdb4107dcc576b90`)
and its paired kernel. This is a static interface map, not a running camera
or an implemented bridge. Apple binaries and decompiler output stay in ignored
private work paths; this document records observations and their limits.

## Application and two connections

The Camera and Photos roles share `/Applications/MobileSlideShow.app` in this
build. PhotoLibrary's `CameraController` sets up the camera at `0x32d4571c`:
it creates a camera device, schedules its run-loop source, installs client and
capture callbacks, and attaches an image queue to the preview layer.

`CameraDeviceCreate` in Camera.framework (`0x31f41ab8`) matches
`IOCameraSensor` and opens an IOKit user client with type 0. This is the sensor
control connection. For example, `IOCameraSensorReadRegister`
(`0x31f5c000`) uses scalar method selector 1, one input and one output.
The kernel contains IOCameraFamily and AppleMicron2020; the latter is the
original sensor driver, not the PinePhone OV5640.

The frame path uses a separate connection. CoreSurface's
`CoreSurfaceAcceleratorCreate` (`0x31af792c`) matches `AppleH1CamIn` and opens
type 0. The kernel contains AppleH1CameraInterface and its
`AppleH1CamInUserClient`. `CoreSurfaceAcceleratorCaptureSurface`
(`0x31af77ec`) submits struct method selector 1 with a 60-byte request.
The request carries three 64-bit asynchronous-reference slots, a destination
CoreSurface ID, sensor dimensions, crop rectangle, transform flags and capture
mode. It is a struct call with callback metadata in the request, not an
`IOConnectCallAsyncMethod` call at this user-space site.

`CoreSurfaceAcceleratorGetRunLoopSource` (`0x31af7494`) creates an
IONotificationPort, registers its Mach port with
`IOConnectSetNotificationPort(connection, 0, port, 0)`, and returns the port's
CFRunLoop source. This establishes the completion delivery path used by the
camera device. Complete kernel-side validation of the capture request and
notification payload remains future work; the stripped H1 method table alone
does not establish all of those semantics.

## Buffers, formats and queue ownership

| Path | Observed target |
| --- | --- |
| Preview sensor/crop request | 400 × 304, transform value 4 |
| Preview destination | 304 × 400, six BGRA CoreSurface buffers |
| Preview stride | `align_up(width, 16) * 4` bytes; allocated height also aligned to 16 |
| Still capture | 1600 × 1200; Camera.framework compresses the result to JPEG and creates a 400 × 300 thumbnail |
| Preview display | `LKImageQueueCreate(304, 400, 2)` attached as layer contents |

`CameraDeviceStartPreview` (`0x31f423a8`) creates the six-buffer pool.
`_CreateBGRABuffer` (`0x31f4219c`) sets the pixel-format value to
`0x42475241` (`BGRA`); its literal and row-stride calculation were checked in
assembly. Preview capture (`0x31f41734`) requests capture mode 0 with a
400 × 304 crop. The completion routine (`0x31f425bc`) emits event 8 and
requests the next preview buffer.

The initial version of this map conflated the crop with the destination.
Follow-up ARM assembly inspection on 1 October establishes that
`CameraDeviceCreate` stores 304 at device offset `0x3c` and 400 at `0x40`.
`CameraDeviceStartPreview` passes those values as width and height to
`_CreateBGRABuffer`; its stride is therefore 1,216 bytes and its allocation
is 486,400 bytes. `CameraDeviceGetPropertiesCopy` publishes the same
304 × 400 dimensions used to create the queue. `_CapturePreviewSurface`
passes integer 4 as the `Transform` dictionary value, and CoreSurface
encodes it as request flags 8 at request offset `0x34`.

`CameraController` attaches this portrait queue to a 320 × 427 preview view.
The inspected live-preview setup contains no additional quarter-turn.
The `+π/2` UIKit transform at `0x32d369ec` belongs to
`StoreAnimationView.initWithFrame:image:`, the saved-photo animation;
it must not be used as evidence of live-preview rotation. The native bridge
must supply a correctly oriented portrait destination in response to the
landscape capture request, without a second rotation at queue insertion.

The image-queue helper (`0x31f42af8`) creates the queue and connects it to the
layer. Its callback (`0x31f42a2c`) obtains the global CoreSurface ID and
`LKCurrentTime`, inserts image type 2, and supplies a release callback that
returns the buffer to the six-buffer pool. `CameraDeviceTakePhoto`
(`0x31f41e1c`) requests capture mode 1 at 1600 × 1200 before JPEG compression.

These are the dimensions and format on the inspected default paths. They are
not a claim that every camera mode uses them. Format constants in an H1
surface-copy routine include BGRA and several YUV formats; that routine is
not sufficient evidence that the capture path accepts every one of them.

## Consequence for later work

OV5640 identity is independent of this path. A later capture implementation
must establish its own CSI buffer format, then provide the observed BGRA
CoreSurface layout, completion delivery and buffer-release lifecycle expected
by this build. The libmegapixels sensor configuration describes Linux RAW/YUV
options; it does not establish the stock application's target format.
No CSI capture, Apple user-client replacement, queue injection or frame
conversion is implemented in Gate 0.

## Reproducible identity

| Inspected file | SHA-256 |
| --- | --- |
| MobileSlideShow | `91957148cfdc743cd172d0bff95b5ceb6e67e866d3035497a98a5b0384774e6f` |
| Camera.framework | `bf5efa154543a2fb20631dca414a53ede872583d6d24ae5e0f2c4141225699a4` |
| PhotoLibrary.framework | `871423b7fb04e35e12d4c3753cb5bc89402a1f6516816dfaca1841ce5b6fe4a9` |
| CoreSurface.framework | `b4c4f5bf8d47e30768a561486118255296b365582cf586da4f7ed4e68f44a3de` |
| IOCameraFamily, extracted Mach-O | `19bf55a8f3e301bf5d67ac3e73003ba32deda64cca9b3a7dac7077541d94c4ea` |
| AppleH1CameraInterface, extracted Mach-O | `a6162fd2f01ae511e3e5586e9c17415331cb04f8d5033ad75e924f68a142aebf` |
| AppleMicron2020, extracted Mach-O | `ceec0198c45ddb77befe5a475c5f9d23d8eb7ac3087e216cf82f2d8df56b7651` |

Private evidence: `work/camera-research-20261001-001/apple-interface/` contains
the extraction manifest and Ghidra results. Embedded drivers were extracted
from their actual page-aligned Mach-O headers; an earlier false header match
is excluded from the accepted manifest.
