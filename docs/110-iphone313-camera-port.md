# 110. Exact-build 7E18 camera port checkpoint

The clean candidate delivers stock H1ISP surfaces and an original kernel JPEG
endpoint through the stock AppleJPEGDriver user client. **It changes zero
Apple userland text words.** On 4 October 2026 the owner accepted profile15
on the physical PinePhone: live preview, shutter, thumbnail and the captured
photo opening in Photos all work. The owner subsequently reopened the photo
after reboot. Private-data recovery decodes three JPEGs and three screenshots.
Camera and photo persistence are accepted; operation remains slow.

This is owner hand-test acceptance. The profile15 UART capture expired before
that test, so its successful Camera operations have no UART trace. A new
exclusive passive capture covered reboot and was closed with UART ACK/SSH exit
0 before recovery. It records a camera PMIC restore failure before halt. The earlier profile14
failure and its two successful JPEG IPC requests remain separate evidence.

An earlier diagnostic profile booted on the PinePhone through normal
AHVBOOT/source and published H1/sensor services. Its 14-word `mediaserverd`
installer completed, but no Camera request was observed. The clean persistent
profile has since booted through normal AHVBOOT/source. The owner returned it
to Jumpdrive. Full recovery passes and the corrected profile15 has been staged
with all 14 files checked and eight rollback files preserved. The corrected
profile has since booted and received the owner acceptance above.
[Compact evidence](../validation/pinephone-iphone313-camera-2026-10-04.json).

The single research-only subagent completed the
[USB/Wi-Fi ranked draft](drafts/7e18-usb-wifi-feasibility.md). With Camera and
photo persistence accepted, shutdown is next, then native USB/usbmux and USB
networking. Camera speed work is paused by the owner.

## Shared hardware and exact-build bindings

The port shares the accepted 1.1.4 OV5640 SCCB/power code, A64 CSI, exclusive
four-buffer DMA ring, orientation/exposure and request/surface ownership.
Sensor tables remain attributed private inputs. Only original code, numeric
ABI facts and hashes are committed; Apple guards, extracted resources and
binaries remain in ignored `work/`.

`applehv/camera_bindings.py` selects by the original kernel hash. Both bindings
cross-link against original synthetic fixtures. Unknown kernels, changed
prefixes, invalid layouts and overlapping slots reject before output creation.
The separate JPEG binding checks the exact 7E18 kernel, driver/client prefixes,
object layout and full four-entry method table. The accepted 1.1.4 production
profile was not rebuilt or replaced.

| Boundary | 4A102 | 7E18 |
| --- | --- | --- |
| Object initializer vptr offset | `0x6c` | `0x64` |
| Retain/release offsets | `0x18` / `0x1c` | `0x10` / `0x14` |
| Command-gate runAction | `0x8c` | `0x84` |
| Work-loop add/remove | `0x68` / `0x6c` | `0x60` / `0x64` |
| Surface width/height/stride | `0x38` / `0x3c` / `0x40` | `0x58` / `0x5c` / `0x60` |
| Surface lock/unlock | CoreSurface `0x68` / `0x6c` | IOSurface `0x60` / `0x64` |
| Descriptor direction | `1` | `3` |
| Stream route | LayerKit portrait preview | H1ISP/CoreMedia/CoreAnimation |
| Raw-frame rotation | Existing 270-degree preview transform | 180 degrees, correcting the owner's upside-down physical preview |

The H1 provider owns its loop, gate, timer and hardware backend. Controls,
captures, aborts, client close and shutdown serialize through the gate.
Idle cleanup stops CSI after three seconds without requests; it releases
camera resources and does not reboot the phone. Shutdown drains pending
destinations before BSD unmount. The owner-disabled timed watchdog remains
disabled in the hardware candidate.

## Stock preview, still and ownership contract

Exact-cache inspection identifies this route:

`PhotoLibrary PLCameraController` → `Celestial AVCapture` → remote FigRecorder
in stock `mediaserverd` → `H1ISP.mediacapture` → IOSurface/H1 → CoreMedia sample
buffers and the preview CALayer. The stock recorder Mach service is
`com.apple.coremedia.recorder`; the Camera UI is in `MobileSlideShow`.
The 1.1.4 LayerKit bitmap adapter is not used by the clean 7E18 profile.

| Boundary | Clean candidate contract |
| --- | --- |
| Preview | Stock 400×304 landscape YUYV, video range, flag zero and full crop. BGRA is also supported if requested. |
| Still | Stock 1600×1200 YUYV, video range, still mode and full crop. Real sensor acquisition stays 640×480; resampling adds no captured detail. |
| Thumbnail | Stock 512×384 BGRA with video-range conversion and bounded downsizing; legacy 400×300 route retained. |
| Destinations | Six pending surfaces with genuine memory descriptors and stock completion callbacks; exclusive four-buffer CSI ring. |
| Metadata | Destination geometry must match the request; stride, allocation, format and task ownership are validated. Allocation metadata is not repurposed as JPEG length. |

The six retained H1ISP preview buffers are confirmed by exact-build inspection.
This preserves the accepted 1.1.4 two-versus-six lesson; it does not establish a
native render rate or justify modifying FigRecorder's queue.

The first clean phone trial rejected four 48-byte thumbnail requests with
`e00002c7`, although both still completions and JPEG encodes succeeded.
Exact 7E18 IOSurface inspection shows that the plain synchronous transfer
leaves its LayerID word uninitialized when compositor flags are zero. The
provider now ignores that unused word for H1ISP and still rejects actual
compositor requests and asynchronous callbacks. Synthetic tests cover arbitrary
unused values, rejection guards, rotated preview/still/thumbnail corners and
allocation preservation. The owner subsequently confirmed the thumbnail and
photo in Photos on profile15. Successful kernel encoding alone remains
insufficient evidence of saving; subsequent recovery decodes the actual JPEGs.

Volume Down now selects Home + Power for exact 7E18. Stock SpringBoard's
`menuButtonUp:` and `lockButtonUp:` take a screenshot while the other button's
timer is active. The shared scheduler sends four spaced edges, retries failed
dispatches and preserves physical holds without duplicate presses. The exact
4A102 binding retains Home + ringer. Recovery now contains three valid 320×480
PNG screenshots. The exact physical button-edge sequence was not captured,
so saved PNGs establish screenshot saving rather than a complete chord trace.

Native sensor-variable translation preserves unrelated OV5640 bits and
verifies AE/AGC, AWB and night-mode writes. Timeout rollback includes a write
that may have reached the sensor before reporting failure. Unsupported
variables reject before SCCB access. Frame-policy translation remains an
inference requiring physical measurement.
[Primary register reference](https://raw.githubusercontent.com/torvalds/linux/v6.12/drivers/media/i2c/ov5640.c).

## Original kernel JPEG endpoint

Stock Celestial `_FigAspenCreateJPEGFromSbuf` opens
`IOServiceNameMatching("AppleJPEGDriver")`, user-client type zero. It calls
scalar selector 2 for readiness, then struct selector 3 with 40-byte input
and output. The original provider keeps the stock user client, task identity
and IPC path, uses its own loop/gate, and never starts the Samsung controller.
Four exact-build kernel method-table **data** words redirect readiness and
encoding; decoder selectors 0/1 return unsupported.

| Selector 3 field | Contract |
| --- | --- |
| Words 0 / 3 | Zero, validated. |
| Words 1 / 4 | Input/output IOSurface IDs, looked up against the current task. |
| Words 2 / 5 | Exact allocation sizes, checked against surface metadata. |
| Word 6 | Ignored on input; genuine compressed byte count on success, zero on failure. |
| Words 7 / 8 | Image dimensions. |
| Word 9 | Stock controller hint; retry/quality semantics are not claimed. |

The compressed surface has format `JPEG`, width 512, height 600, stride 2048
and allocation `0x12c000`. These describe storage, not photo dimensions in its
JPEG header. Both surfaces are retained, locked, prepared and mapped during
encoding. Aliasing, invalid metadata and capacity overruns reject. Output
cache lines are cleaned; preparations, locks and mappings end before a
successful reply. Failed cleanup returns an error with zero output length.

The original freestanding encoder writes baseline 4:2:2 JPEG using integer
DCT, fixed quantizers, original canonical Huffman tables and edge replication.
It has no heap allocation, floating point or unresolved runtime helpers.
Video-range `yuvs` and full-range `yuvf` are supported. Independent Pillow
checks decode color, partial MCUs and stock 1600×1200 output; capacity and
ownership failures are fault-injected. These are host JPEG results, not stock
Camera IPC or PhotoLibrary acceptance. Image quality and on-phone encoding
latency remain unmeasured.
[JPEG format reference](https://www.w3.org/Graphics/JPEG/itu-t81.pdf).

## Retained diagnostic and signing boundary

The earlier adapter selected VGA BGRA and called stock Celestial software JPEG
through 14 changed shared-cache text words in `mediaserverd`. QEMU and the
physical diagnostic boot verified installation and restored RX protections.
**Installation success does not prove Camera execution is safe:** modified
signed text previously caused `cs_invalid_page` in 7E18. The captured diagnostic
windows have no such error, but have no Camera request either.

`build_pinephone_camera_launch.py` now requires explicit
`--diagnostic-userland-text`; its specifications are diagnostic-only. The clean
profile has neither this installer nor its shared-map/check syscall hooks.
Signing and FairPlay checks remain unchanged. If Camera exits or hangs,
inspect `cs_invalid_page` first and preserve the failure; never suppress it.
Historical VM-copy/rollback receipts remain in the compact validation record.

## Physical staging and candidates

Private workspace: `work/iphone313-camera-20261003-001/`.

| Candidate | State |
| --- | --- |
| `profile11-native-preview` | Diagnostic only; staged and booted, RAM-backed data, 14 text words. Manifest `704c54bfb845df4e2458546b9d466ffc6b5bbb694e3fd72d64d50a6acc0611cd`. Camera request unobserved. |
| `profile12-native-persistent` | Earlier diagnostic construction, never staged; excluded from the clean final route. |
| `profile13-clean-preview` | Stock YUYV geometry, original kernel JPEG, zero userland text changes, RAM-backed data. Prepared for fresh guarded trial. Manifest `8ef859e86088340482860df130a9878f74db1887297e619264198295382acabe`. |
| `profile14-clean-persistent` | Booted clean Camera/activation payloads with writes bounded to private 7E18 data. Live upside-down preview and two real stock JPEG encodes; four thumbnail failures and no saved Photos image. Manifest `16a8f19ca4b9f013f6b7b7a8233c0ef3548425328e876c0208dda9275d1d325b`. |
| `profile15-upright-thumbnail` | Owner accepts preview, shutter, thumbnail, Photos and reopening after reboot. Three JPEGs and three screenshots decode from private data. Unused-LayerID fix, 180-degree raw-frame correction and exact 7E18 Home + Power shortcut included. Activation, JPEG payload and private-data storage policy retained. Manifest `ead7561f92faf6be2a860aa1d154c3595e57bcf29641dfd838bf2daf56d74dbb`. Camera PMIC restore error -7 blocks shutdown. |
| `camera-qemu12-clean/profile` | Isolated publication check. OV5640/CSI/Goodix are unmodeled; never stage it on the phone. |

Before the diagnostic boot, all 14 regions were read; immutable regions matched
preserved baselines and four HFS headers were clean. Normal staging verified
14 old/new profile files, preserved eight rollback files and changed only five
files in the isolated 7E18 AHVBOOT profile. M68/N45, selector, root and data were
not written. An unpaced UART attempt failed before `source`; the successful
attempt paced commands and SHA-verified the complete addressed script RAM dump.

Physical receipts record root at 14.455 seconds, display at 14.502, launchd
at 35.793 and real touch readiness at 124.264. H1/sensor publication and the
diagnostic installation completed; no Camera request or photo was observed.
UART close was acknowledged and SSH exited zero. That diagnostic run's recovery
later passed full root/data fsck and protected-region checks. Its unchanged
storage receipt does not cover the later persistent clean run.

The clean profile14 trial ran for 3,383.92 seconds in the capture. Before boot,
the full current root/data copies passed fsck and protected regions matched.
English preferences were verified on both private-data user homes. The owner
opened Camera, confirming that local activation permits app access. Signed
text was unchanged. UART records four thumbnail failures, two successful JPEG
encodes and continued preview; the owner reports no freeze after capture.

The Power slider reached launchd `reboot(RB_HALT)`, clean camera shutdown and
USB-policy restoration, but no `MACH Reboot` marker. The owner observed black
with backlight still on and reset into Jumpdrive. This is an unresolved shutdown
failure, not a clean-reboot result. Full post-run readback and fsck pass: both
volumes retain the clean bit, root is unchanged, and every byte outside private
7E18 data matches the verified pre-run image. All protected M68/N45/GPT regions
match. The recovered Camera directories are empty. Timed watchdogs remain
disabled. Automount is paused only
during active recovery/staging/capture and resumed when hardware work pauses.

The full 1 GiB rollback remains retained and was rehashed during clean-bundle
preparation: `6cdcddd2b5cf25d23568824fec94eefd907c47a5eeef92749e5f5f2bb9596624`.
The persistent clean trial permits writes only to private 7E18 data sectors
`7141376..8189951`, excluding M68/N45/root.

## Profile15 persistence recovery

The owner confirms that the same photo reopened in Photos after reboot.
Readback of the full isolated 1 GiB region and all 14 protected intervals
preserves root, M68, N45 and GPT hashes. Private data contains three independently
decoded 1600×1200 JPEGs and three 320×480 PNG screenshots. The final Camera
screenshot shows upright live preview and its thumbnail. The JPEG geometry
still comes from resampled VGA acquisition. No pre-reboot JPEG hash exists;
this is owner persistence acceptance plus actual post-reboot files, without a
byte-identical pre/post-reboot claim.

The original data copy passes read-only fsck with exit 0 but has its clean bit
clear after the forced reset. It is retained unchanged, SHA-256
`48122e0c64fe378833b43c46592a6102b8023f3da8f1a2df6ab72c309d0f50d2`.
Genuine host `fsck_hfs -fy` on an isolated copy repairs only five bytes in the
primary volume-header sector. All six image hashes remain unchanged across
that repair. A strict preimage/bounds guard permits exactly one 512-byte write
at absolute eMMC sector `7141378`, inside private 7E18 data. Complete physical
data readback matches the clean fsck copy, SHA-256
`0a10973ed65ce16046dd7430e3978d4703e48db05980cf7f1cb466e874f2cdec`.
Full-window readback matches the corresponding repaired host image, SHA-256
`7a80c029d3c1f1acf34566602cc66037dbb85b2a2d4693bc17f5d99db21d06ff`.
The failed dirty-bit receipt is preserved alongside the passing repaired
receipt; no clean guest shutdown is claimed. The 14-region scan was performed
after hardware execution and before the bounded header repair, whose bounds
and full-window readback prove no additional protected-region writes.

Fresh UART records launchd `reboot(RB_HALT)`, then camera restoration with
CSI/standby/guards passing but PMIC power error `-7`. The module reports
`AppleHV camera: shutdown restore failed error=-7` and panics. No
`cs_invalid_page` appears in that capture. This failure must be repaired rather
than suppressed. Independently, the native CPU wrapper handles restart but
falls back to the original platform for halt; native poweroff remains open.
Both captures are explicitly closed. Jumpdrive exports are read-only and
udiskie/gvfs are resumed while offline driver work proceeds.

## Checks and next acceptance

`make test` passes **56 CTests and 562 Python tests, none skipped**. Coverage
includes both camera ABIs, six-slot ownership, stock still resampling/video
range, kernel JPEG decoding, cleanup faults and guarded cross-links.

Clean QEMU run 3 lasts 110.409 seconds, mounts root, passes both AES checks,
publishes H1/sensor and kernel JPEG, and preserves its read-only 1 GiB image.
No panic or `cs_invalid_page` appears in UART. Its broad Stage 2 result is
false because `BOOT_TIME` is absent. Exception logging was disabled in this
compact capture, so exception counts are unknown. The prior traced run is
retained: it stopped at 68 Undefined events, beginning with an EL0 VFP
instruction, before `BOOT_TIME`; no attribution to JPEG encoding is established.

The fresh frozen 1.1.4 regression reaches root/AES, original AppleH1CLCD startup,
two native display presentations, `BOOT_TIME` and clean `MACH Reboot`, with its
disk unchanged. Its broad checker is false because Camera publication and a
display user-client marker are absent. This run does not establish interactive
SpringBoard or a new physical 1.1.4 Camera result; earlier accepted receipts
remain separate.

Update, 5 October: Camera restoration and native Power-slider RB_HALT now have
owner poweroff acceptance, continuous UART and complete clean read-only recovery.
All six prior image hashes match; a fourth JPEG decodes. M68/N45/GPT and all
bytes outside private data remain unchanged. [Halt evidence](111-iphone313-native-halt.md).
Native MUSB/stock usbmux and ordinary laptop pairing are now the main track,
then USB networking. Sensor coverage proceeds in parallel.
Camera speed work is paused by the owner. CPU clock changes require permission
and timed watchdogs remain disabled.
