# Next 7E18 configuration and Mux gates

Read-only inspection, 2026-10-07. Exact kernel SHA-256
`f36a88d611d3b906ae858f377e21853b40b214b2bea99cb2f988e380698e6ce9`.
Evidence is the preserved stock kernel/plists, read-only Ghidra operations,
our guarded bindings, and completed quiet3 UART. No phone access, service start,
source edit, Apple-code transcription or new success claim.

Quiet3 already validated a **62-byte family-generated configuration buffer**
before connection: two interfaces, five pipes. The buffer passed our numeric
validator; it has not yet reached the host successfully. The original root
plist has four configuration intentions (default third); our bounded native
description intentionally supplies one supported configuration with value 1.
Keep that distinction: do not expect wire configuration 3 or Ethernet yet.

| Field | Validated native publication, pending wire acceptance |
| --- | --- |
| Device | VID/PID `05ac:1290`, one configuration, EP0 MPS 64, full speed |
| Configuration | length 9, type 2, total 62 (`0x003e`), interfaces 2, value 1; native arguments attributes `0xc0`, MaxPower 50 (100 mA) |
| Interface 0 | alt 0; class/subclass/protocol `06/01/01`; three pipes |
| PTP pipes | OUT `01`, bulk IN `81`, interrupt IN `82`; MPS 64; interrupt interval 64 |
| Interface 1 | alt 0; class/subclass/protocol `ff/fe/02`; two pipes |
| Mux pipes | bulk OUT `02`, bulk IN `83`; MPS 64, interval 0 |

Acceptance sequence for the next guarded trial:

1. After the legitimate unsupported qualifier STALL, GET_DESCRIPTOR(config 0)
   with `wLength=9` must return status 0 and exactly 9 bytes; header has
   `09 02 3e 00 02 01`, with string index captured rather than guessed.
   The subsequent request for 62 bytes must return status 0 and all 62 bytes.
   Host sysfs/lsusb must show the stable device and matching interfaces.
2. Real SET_CONFIGURATION(1), setup `00 09 01 00 00 00 00 00`, must finish its
   zero-length IN status successfully. GET_CONFIGURATION must return one byte
   `01`. Record all five endpoint activations, native errors and cancellation
   counts; no success derived only from submitting the status request.
3. Expect the laptop's **existing udev add rule** to write
   `bConfigurationValue=0` and activate usbmuxd for `05ac:1290`; bind also
   activates it. Consequently SET_CONFIGURATION(0) followed by (1) is a normal
   continuation. Preserve deactivation/abort ordering, and require endpoints
   to reactivate without stale queues. Inactive usbmuxd while Jumpdrive
   `1209:4201` runs is normal: its identity does not match this rule. No service
   was started during inspection.
4. usbmuxd must claim interface 1, read language/serial descriptors, and report
   this synthetic 40-hex identity. Then require the Mux version exchange and
   a visible device via `idevice_id -l`. The current reader captures EP0 only;
   a Mux claim requires daemon evidence and real device bulk completions, not
   an EP0-only capture claim. Upstream host behavior includes opposite-direction
   endpoints and explicit terminating ZLPs for exact MPS multiples.
   [Host USB path](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/master/src/usb.c).
5. Require local pairing/session success and `ideviceinfo` returning version
   `3.1.3`. Then sustain `idevicesyslog` and retrieve one existing DCIM JPEG by
   ordinary AFC; compare its SHA-256 with the retained photo. No new media
   writes, Apple/carrier traffic, or real identity reuse. Stock screenshotr is
   absent; screenshot acceptance remains a separate authentic-service gate.

The stock numeric chain is setup receiver `0xc0482030` → descriptor dispatcher
`0xc04800a8` → config tail `0xc047ffa8` → serializer `0xc047eeac` → EP0 submit
`0xc047fc8c`. Instructions `0xc048007c..0xc048008c` clamp transfer length to
`min(serialized_length,wLength)`. SET_CONFIGURATION handler `0xc0480b9c`
calls native preparation slot `0x374`, activates each interface through
`0xc047ab44`, then sends status and updates family configuration at `+0x6c`.
Pipe activation `0xc047bb94` calls native slot `0x378`. Mux activation message
`0xe3ff8110` reaches `0xc04ec3b4` and starts two pending reads via `0xc04ec004`;
deactivation `0xe3ff8111` stops its resubmission before cancellation.

Transfer requirements to watch next: stock Mux reads scatter/gather memory
descriptors, replenishes two asynchronous reads, and assembles data until a
short transfer/ZLP; its message ceiling is 65,535. The native request pool is
32, FIFO capacity 8,192; five selected FIFO offsets are
`576/64/1088/1600/2112` for `01/81/82/02/83`. Nonzero timeouts and iso remain
explicitly rejected. Actual IN advances only on a real TX completion latch;
OUT backpressure retains the received packet until a stock request exists.
Complete/unlink exactly once, complete the memory descriptor, then let the
family free asynchronous requests; never use a request after its callback.
Stock Mux explicitly queues a zero-byte IN request when a message is a multiple
of 64, matching the native queue's no-implicit-ZLP contract.

Mux input/version functions `0xc04eebfc`/`0xc04ebd38` accept versions 1/2;
headers are 8/16 bytes, protocol 0 is version and 6 is TCP. The host initiates
version 2 and subsequently negotiates sessions. Stock new-session function
`0xc04ee198` opens a BSD stream to `127.0.0.1` at the requested port, so port
62078 is the lockdownd gate after transport. Do not replace this stock framing.
[Host Mux path](https://raw.githubusercontent.com/libimobiledevice/usbmuxd/master/src/device.c).

One observation caution: native `configured` is a preparation/admission flag,
not the stock `+0x6c` wire configuration value. SET_CONFIGURATION(0) clears
stock state and deactivates pipes; the current native flag is reset by USB
reset rather than that path. Use GET_CONFIGURATION plus actual endpoint state
as the acceptance evidence; a stale report boolean is not configuration proof.

Private numeric inspection receipt: `work/usb-stall-20261007-001/stock-config-mux-evidence.json`,
SHA-256 `52ab3c43d680d17f61bc5e0daee9c15ada7ce33bd8680af58db3d109a074461f`.
